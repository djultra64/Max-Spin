"""Exercise native generation and relink with original synthetic x86 inputs. djultra64."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
FRONTEND = ROOT / "native-linux"
WINDOWS_HOST = sys.platform == "win32"
ENTRY = 0x11000


def synthetic_input(value):
    base, section_offset = 0x10000, 0x1000
    # mov eax, immediate; ret. The words below describe this one section and
    # a blank XBE certificate and import table.
    code = b"\xb8" + struct.pack("<I", value) + b"\xc3"
    header = bytearray(section_offset)
    header[:4] = b"XBEH"
    struct.pack_into("<9I", header, 0x104, base, section_offset, 8192, 0x178, 0,
                     base + 0x300, 1, base + 0x200, 0)
    struct.pack_into("<I", header, 0x128, ENTRY ^ 0xA8FC57AB)
    struct.pack_into("<I", header, 0x158, (base + 0x800) ^ 0x5B6D40B6)
    struct.pack_into("<6I", header, 0x200, 4, ENTRY, len(code), section_offset,
                     len(code), base + 0x240)
    header[0x240:0x246] = b".text\0"
    struct.pack_into("<I", header, 0x300, 0x1D0)
    title = "Synthetic CPU test".encode("utf-16-le")
    header[0x30C:0x30C + len(title)] = title
    return header + code


def manifest_for(tree, image):
    frontend = tree / "native-linux"
    result = json.loads((frontend / f"analysis/{image}/manifest.json").read_text())
    output = frontend / f"src/recomp/{image}"
    expected = result["generation"]["outputs_sha256"]
    actual = {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
              for path in output.iterdir() if path.is_file()}
    if actual != expected:
        raise RuntimeError(f"{image}: output bytes differ from the manifest")
    return result


def run_logged(command, log, **kwargs):
    with log.open("wb") as stream:
        result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT,
                                timeout=60, **kwargs)
    if result.returncode:
        print(log.read_text(encoding="utf-8", errors="replace"), file=sys.stderr)
        result.check_returncode()


def build_and_run(tree, image, compiler, expected):
    generated = tree / "native-linux/src/recomp" / image
    executable = tree / (image + (".exe" if WINDOWS_HOST else ""))
    driver = tree / "driver.c"
    run_logged([
        compiler, "-std=gnu11", "-O2", f"-I{generated}", f"-DEXPECTED={expected}",
        str(driver), *(str(path) for path in sorted(generated.glob("*.c"))),
        "-o", str(executable),
    ], tree / f"{image}-compile.log")
    run_logged([str(executable)], tree / f"{image}-run.log")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir()
    fresh, cached = work / "fresh", work / "cached"
    frontend = fresh / "native-linux"
    (frontend / "config").mkdir(parents=True)
    (frontend / "src").mkdir()
    assets = fresh / "assets"
    assets.mkdir()
    images_path = FRONTEND / "config/images.json"
    images = json.loads(images_path.read_text())
    shutil.copy2(images_path, frontend / "config")
    shutil.copy2(FRONTEND / "pipeline.py", frontend)
    for path in (FRONTEND / "src").glob("*.c"):
        shutil.copy2(path, frontend / "src")
    (fresh / "driver.c").write_text(
        '#include "recomp_funcs.h"\n'
        'RECOMP_TLS uint32_t g_eax, g_esp;\n'
        'int main(void) {\n'
        '    g_esp = 0x2000;\n'
        '    xbe_entry_point();\n'
        '    if (g_eax != EXPECTED || g_esp != 0x2004 || sizeof(void *) != 8) return 1;\n'
        '    void (*entry)(void) = recomp_lookup(0x11000);\n'
        '    if (!entry || recomp_lookup(0x11001)) return 2;\n'
        '    g_eax = 0;\n'
        '    entry();\n'
        '    return g_eax != EXPECTED || g_esp != 0x2008;\n'
        '}\n',
        encoding="ascii",
    )
    env = dict(os.environ, TOPSPIN_SDK_ROOT=str(ROOT / "vendor/xboxrecomp"),
               PYTHONUTF8="1", PYTHONDONTWRITEBYTECODE="1")
    values = {image: 1957 + index for index, image in enumerate(images)}
    for image, filename in images.items():
        (assets / filename).write_bytes(synthetic_input(values[image]))
        run_logged([sys.executable, str(frontend / "pipeline.py"), image],
                   fresh / f"{image}-pipeline.log", env=env, cwd=fresh)
        build_and_run(fresh, image, args.cc, values[image])

    shutil.copytree(fresh, cached)
    for image in images:
        run_logged([sys.executable, str(cached / "native-linux/pipeline.py"), image, "--recomp-only"],
                   cached / f"{image}-cached-pipeline.log", env=env, cwd=cached)
        original = manifest_for(fresh, image)["generation"]
        reused = manifest_for(cached, image)["generation"]
        if (original["analysis_mode"] != "fresh" or reused["analysis_mode"] != "cached"
                or not original["analysis_sha256"]
                or any(original[key] != reused[key] for key in
                       ("analysis_sha256", "sdk_generator_sha256", "outputs_sha256"))):
            raise RuntimeError(f"{image}: changed analysis or generated bytes after reuse")
        print(f"PASS {image}: synthetic input analyzed, generated C linked and executed, "
              "cached output identical", flush=True)


if __name__ == "__main__":
    main()
