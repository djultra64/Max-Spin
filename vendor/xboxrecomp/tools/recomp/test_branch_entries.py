"""
Self-check for direct branches to code that no function starts at.

Run: py -3 tools/recomp/test_branch_entries.py

A false start can cut a routine in two, and a branch of the first half then
points into the middle of the second. In Top Spin's Career, opening a
tournament ran 0x0003C950, whose early exit is the epilogue at 0x0003CA55.
The block before it follows a ret and opens with a push, so it was taken for a
function, and the exit became a call to a stub that stops the program.

The pass gives such a target its own entry. It must leave the existing extents
alone, keep the new entries behind all other bodies in the split output, and
leave a target unresolved when it is data, is incomplete, or reads the flags
of its branch. A start in the middle of an instruction cuts a routine without
leaving even a stub, so that routine gets its extent back.
"""

import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))

from tools.recomp import config  # noqa: E402
from tools.recomp.translator import (  # noqa: E402
    BatchTranslator, FunctionTranslator)

BASE = 0x00010000
PIECE = BASE + 0x10       # false start: the routine's own out-of-line tail
EXIT = BASE + 0x18        # the shared epilogue, inside PIECE
OTHER = BASE + 0x40

_SAVED = {}


def setup_function():
    _SAVED.update(vars(config))


def teardown_function():
    # The layout is shared with every other test of the same run.
    vars(config).update(_SAVED)


def _entry(start, end, method="call_target"):
    return {"start": f"0x{start:08X}", "end": end, "_addr": start,
            "size": end - start, "detection_method": method}


def _translator(func_db, *code):
    image = bytearray(b"\xCC" * 0x100)
    for va, text in code:
        data = bytes.fromhex(text)
        image[va - BASE:va - BASE + len(data)] = data
    config._install(
        [config.Section(".text", BASE, len(image), 0x0000, len(image), True)],
        entry_point=BASE, kernel_thunk_addr=BASE, origin="branch-entry-test")
    return FunctionTranslator(bytes(image), func_db)


def _split(exit_code="5d83c40cc20800", piece="56 90909090909090"):
    """push ebp; test al, al; je EXIT; ret  /  push esi; nops; <exit_code>"""
    end = EXIT + len(bytes.fromhex(exit_code))
    db = {BASE: _entry(BASE, BASE + 6),
          PIECE: _entry(PIECE, end, "gap_prologue")}
    return db, _translator(db, (BASE, "55 84c0 7413 c3"),
                           (PIECE, piece), (EXIT, exit_code))


def test_exit_inside_a_false_start_gets_an_entry():
    db, translator = _split()
    before = {start: dict(info) for start, info in db.items()}
    assert translator.discover_branch_entries() == {EXIT}
    assert db[EXIT]["end"] == EXIT + 7
    assert all(db[start] == info for start, info in before.items())
    caller = translator.translate_function(BASE, db[BASE])
    assert f"sub_{EXIT:08X}(); return;" in caller, caller
    body = translator.translate_function(EXIT, db[EXIT])
    assert "POP32(esp, ebp);" in body and "ret 8" in body, body
    print("ok  exit_inside_a_false_start_gets_an_entry")


def test_loop_above_a_secondary_entry_gets_an_entry():
    # The routine loops from its end to BASE + 1. A table names BASE + 3.
    db = {BASE: _entry(BASE, BASE + 6),
          BASE + 3: _entry(BASE + 3, BASE + 6, "tail_jump_alias")}
    translator = _translator(db, (BASE, "56 90 49 75fc c3"))
    db[BASE]["end"] = db[BASE + 3]["end"] = BASE + 6
    assert translator.discover_branch_entries() == {BASE + 1}
    body = translator.translate_function(BASE + 1, db[BASE + 1])
    assert f"goto loc_{BASE + 1:08X};" in body, body
    print("ok  loop_above_a_secondary_entry_gets_an_entry")


def test_uncovered_code_and_entries_that_need_each_other():
    # BASE jumps to OTHER, OTHER to OTHER + 8, and that one back to OTHER.
    db = {BASE: _entry(BASE, BASE + 2)}
    translator = _translator(db, (BASE, "eb3e"), (OTHER, "84c0 7404 c3"),
                             (OTHER + 8, "49 ebf5"))
    db[BASE + 0x44] = _entry(BASE + 0x44, BASE + 0x45)
    assert translator.discover_branch_entries() == {OTHER, OTHER + 8}
    print("ok  uncovered_code_and_entries_that_need_each_other")


def test_no_return_call_and_continuation_are_complete():
    db, translator = _split("e8e3ffffffcc")              # call BASE; int3
    assert translator.discover_branch_entries() == {EXIT}
    db, translator = _split("4949")                      # runs into OTHER
    db[EXIT + 2] = _entry(EXIT + 2, EXIT + 3)
    translator = _translator(db, (BASE, "55 84c0 7413 c3"),
                             (PIECE, "56 90909090909090"), (EXIT, "4949c3"))
    assert translator.discover_branch_entries() == {EXIT}
    body = translator.translate_function(EXIT, db[EXIT])
    assert f"sub_{EXIT + 2:08X}();" in body, body
    print("ok  no_return_call_and_continuation_are_complete")


def test_unsafe_targets_stay_unresolved():
    for name, exit_code, piece in (
            ("reads the branch's flags", "7401c3c3", "56 90909090909090"),
            ("reads its carry after an inc", "4083d000c3", "56 90909090909090"),
            ("jumps to a missing body", "eb60", "56 90909090909090"),
            ("runs off its body", "4949", "56 90909090909090"),
            ("calls a missing body", "e853000000c3", "56 90909090909090"),
            ("middle of an instruction", "9090c3", "56 9090909090 b801")):
        db, translator = _split(exit_code, piece)
        assert translator.discover_branch_entries() == set(), name
    # A branch in bytes the routine never reaches is no evidence.
    db = {BASE: _entry(BASE, BASE + 6),
          PIECE: _entry(PIECE, PIECE + 12, "gap_prologue")}
    translator = _translator(db, (BASE, "c3 84c0 7413 c3"),
                             (PIECE, "56 90909090909090 5dc3"))
    assert translator.discover_branch_entries() == set()
    print("ok  unsafe_targets_stay_unresolved")


def test_start_inside_an_instruction_does_not_cut_a_routine():
    # push ebp; mov ebp, esp; mov eax, imm32 with a "start" in the immediate;
    # then the part that was cut off: pop ebp; ret.
    false_start = BASE + 5
    for method, expected in (("prologue", {BASE}), ("cc_boundary", set())):
        db = {BASE: _entry(BASE, BASE + 8, method),
              false_start: _entry(false_start, BASE + 9),
              OTHER: _entry(OTHER, OTHER + 1)}
        translator = _translator(db, (BASE, "558bec b811223344 5dc3"),
                                 (OTHER, "c3"))
        assert translator.rejoin_split_instructions() == expected, method
        body = translator.translate_function(BASE, db[BASE])
        assert ("POP32(esp, ebp);" in body) == bool(expected), body
    print("ok  start_inside_an_instruction_does_not_cut_a_routine")


def test_new_entries_leave_the_other_files_alone():
    def generate(discover):
        db, translator = _split()
        batch = BatchTranslator.__new__(BatchTranslator)
        batch.translator, batch.func_db = translator, db
        batch.classification_db = {}
        if discover:
            translator.discover_branch_entries()
        with tempfile.TemporaryDirectory() as folder:
            batch.translate_batch_split(sorted(db.items()), folder,
                                        chunk_size=250)
            return {name: open(os.path.join(folder, name),
                               encoding="utf-8").read()
                    for name in os.listdir(folder)}

    old, new = generate(False), generate(True)
    assert "recomp_stubs_unresolved.c" in old
    assert "recomp_stubs_unresolved.c" not in new
    assert old["recomp_0000.c"] == new["recomp_0000.c"]
    assert re.findall(r"^void (\w+)", new["recomp_0001.c"], re.M) == [
        f"sub_{EXIT:08X}"]
    print("ok  new_entries_leave_the_other_files_alone")


if __name__ == "__main__":
    test_exit_inside_a_false_start_gets_an_entry()
    test_loop_above_a_secondary_entry_gets_an_entry()
    test_uncovered_code_and_entries_that_need_each_other()
    test_no_return_call_and_continuation_are_complete()
    test_unsafe_targets_stay_unresolved()
    test_start_inside_an_instruction_does_not_cut_a_routine()
    test_new_entries_leave_the_other_files_alone()
    print("branch_entries: ALL PASS")
