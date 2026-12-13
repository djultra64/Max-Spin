"""Validate the per-device record written by pc_gpu_choose. djultra64."""
import re

ADAPTER = re.compile(
    r'\[PC-GPU\] (?:discrete|integrated) adapter=.+? vendor=[\da-f]{4,8} '
    r'device=[\da-f]{4,8} driver=[\da-f]{8} queue=\d+\b')
VALIDATION = re.compile(r'\b(?:VUID-|SYNC-HAZARD-|validation\s+(?:error|warning)\s*:)', re.I)


def check_vulkan_logs(scenario, **logs):
    # A validation layer can report invalid use despite a successful exit.
    for label, output in logs.items():
        for line in output.splitlines():
            if VALIDATION.search(line):
                raise RuntimeError(f"{scenario} {label} Vulkan validation diagnostic: {line[:350]}")


def hardware(scenario, output, count=1):
    check_vulkan_logs(scenario, renderer=output)
    records = ADAPTER.findall(output)
    if len(records) != count or output.count('[PC-GPU]') != count:
        raise RuntimeError(f"{scenario}: expected {count} hardware GPU records, got {len(records)}\n"
                           + output[-2000:])
    return records
