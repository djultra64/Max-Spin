"""Configuration, source identity and coverage of PC submission. djultra64."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import unittest

NATIVE = Path(__file__).resolve().parents[1] / "native-linux"
PROFILES = json.loads((NATIVE / "config/command-producers.json").read_bytes())
IMAGES = json.loads((NATIVE / "config/images.json").read_bytes())
LENGTHS = dict(flush=45, submit=176, drain=107)


def code_at(image, address, length):
    base, = struct.unpack_from("<I", image, 0x104)
    count, table = struct.unpack_from("<II", image, 0x11c)
    for index in range(count):
        flags, start, _, offset, size = struct.unpack_from("<5I", image, table-base+56*index)
        if flags & 4 and start <= address and address+length <= start+size:
            return image[offset+address-start:offset+address-start+length]
    raise AssertionError(f"Not an executable range at {address:08X}")


def fake_function(address, role):
    code = (f"void sub_{address}(void)\n{{\n"
            "    (void)0; /* sfence: cache/ordering hint, nothing to model */\n"
            "    if (TEST_NZ(_fa, _fb)) goto loc_00011000; /* jne: not equal / not zero */\n\n"
            "loc_00011234: ;\n")
    if role != "flush":
        code += "    ecx = MEM32(esi + 0x1C10);\n"
        code += "    MEM32(ecx + 0x40) = " + ("edx" if role == "submit" else "esi") + ";\n"
    return code + "    esp += 4; return;\n}\n"


class CommandProducers(unittest.TestCase):
    def test_profiles(self):
        self.assertEqual(set(PROFILES), set(IMAGES))
        for profile in PROFILES.values():
            self.assertEqual(set(profile), set(LENGTHS) | {"sha256"})
            self.assertRegex(profile["sha256"], "^[a-f0-9]{64}$")
            for role in LENGTHS:
                self.assertRegex(profile[role], "^[A-F0-9]{8}$")

    @unittest.skipUnless(shutil.which("cmake"), "requires CMake")
    def test_only_checked_producers_are_rewritten(self):
        with tempfile.TemporaryDirectory(prefix="pc commands ") as name:
            root = Path(name)
            for d in ["cmake", "config"]:
                (root/d).mkdir()
            shutil.copy(NATIVE/"cmake/CommandProducers.cmake", root/"cmake")
            data = dict(flush="00011000", submit="00012000", drain="00013000")
            contents = "".join(fake_function(data[role], role) for role in LENGTHS)
            data["sha256"] = hashlib.sha256(contents.encode()).hexdigest()
            (root/"config/command-producers.json").write_text(json.dumps({"test": data}))
            src = root/"recomp_0001.c"
            other = root/"recomp_0002.c"
            original = contents + "void unrelated(void) { record(); }\n"
            src.write_bytes(original.replace("\n", "\r\n").encode())
            other.write_text("void extra(void) {}\n")
            script = root/"test.cmake"
            script.write_text('cmake_minimum_required(VERSION 3.20)\n'
                              'include(cmake/CommandProducers.cmake)\n'
                              'file(GLOB inputs "recomp_*.c")\n'
                              'topspin_command_producers(test inputs)\n'
                              'file(WRITE selected.txt "${inputs}")\n')

            def run():
                return subprocess.run(["cmake", "-P", str(script)], cwd=root, capture_output=True,
                                      text=True)

            good = run()
            self.assertEqual(good.returncode, 0, good.stderr)
            derived = root/"commands/test"/src.name
            self.assertEqual([Path(p) for p in (root/"selected.txt").read_text().split(";")],
                             [derived, other])
            self.assertEqual(src.read_text(), original)
            parsed = derived.read_text()
            self.assertEqual(parsed.count("pc_commands_fence(eax)"), 3)
            self.assertEqual(parsed.count("pc_commands_publish("), 2)
            self.assertEqual(parsed.count("ecx = ready;"), 2)
            self.assertEqual(parsed.count("edx = ready;"), 1)
            self.assertEqual(parsed.count("record();"), 1)
            src.write_text(original.replace("return;", "return; /* change */", 1))
            with self.subTest("changed producer"):
                self.assertIn("Unreviewed command producers", run().stderr)
            src.write_text(original)
            other.write_text(original)
            with self.subTest("duplicate"):
                self.assertIn("Duplicate command producer", run().stderr)
            src.write_text("")
            other.write_text("")
            with self.subTest("no producer"):
                self.assertIn("Missing USA command producers", run().stderr)

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_ASSETS"), "needs a private USA copy")
    def test_all_usa_fences_and_publications(self):
        hashes = json.loads((NATIVE/"config/original-images.json").read_bytes())
        for name, profile in PROFILES.items():
            with self.subTest(image=name):
                image = (Path(os.environ["TOPSPIN_INPUT_ASSETS"])/IMAGES[name]).read_bytes()
                self.assertEqual(hashlib.sha256(image).hexdigest(), hashes[IMAGES[name]])
                for role, length in LENGTHS.items():
                    body = code_at(image, int(profile[role], 16), length)
                    self.assertEqual(body.count(b"\x0f\xae\xf8"), 1)  # sfence
                    self.assertEqual(body.count(struct.pack("<I", 0x100410)), 3)
                    self.assertEqual(body[-1], 0xc3)
                    if role == "submit":
                        self.assertEqual(body.count(b"\x89\x51\x40"), 1)
                    if role == "drain":
                        self.assertEqual(body.count(b"\x89\x71\x40"), 1)

    @unittest.skipUnless(os.getenv("TOPSPIN_INPUT_GENERATED"), "needs a private translation")
    def test_generated_producer_identity(self):
        generated = Path(os.environ["TOPSPIN_INPUT_GENERATED"])
        for name, profile in PROFILES.items():
            with self.subTest(image=name):
                bodies = {}
                for path in (generated/name).glob("recomp_0*.c"):
                    raw = path.read_bytes().replace(b"\r\n", b"\n")
                    if b"0x100410) =" not in raw:
                        continue
                    for address, body in re.findall(
                            rb"^void sub_([A-F0-9]{8})\(void\)\n(\{\n.*?^}\n)", raw, re.M | re.S):
                        if b"MEM32(eax + 0x100410) =" in body:
                            self.assertNotIn(address.decode(), bodies)
                            bodies[address.decode()] = b"void sub_"+address+b"(void)\n"+body
                self.assertEqual(set(bodies), {profile[key] for key in LENGTHS})
                digest = hashlib.sha256(b"".join(bodies[profile[key]] for key in LENGTHS))
                self.assertEqual(digest.hexdigest(), profile["sha256"])


if __name__ == "__main__":
    unittest.main()
