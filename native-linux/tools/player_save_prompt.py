"""Adapt the verified USA PlayerCreator save status during local setup. djultra64."""
import hashlib
import struct

ARCHIVE = 'Media/PlayerCreatorMenuPart/Rui/Base.rui'
TEXT_ID = 'pc_Saving'
# SHA-256 of the exact UTF-16LE value in each runtime string table.
TABLES = {
    'StringTables/eng/StringTable.dat': 'cd634e5b9f98986d52460ff14fa64bf9d3a177fd27be54458e8e734f8b923730',
    'StringTables/fre/StringTable.dat': '2cc4f32d9afbc7747f14e7e833672d914cd0fd41e07c0ef25bade1e0c6e74bf5',
    'StringTables/ger/StringTable.dat': '3119f67263aea1d2fed6e70b125451fa27477d2f807d7d8b2c040a2c6841de4b',
}


def patch_table(data, expected):
    """Keep the first localized sentence, preserving all other string records."""
    if not data:
        raise ValueError('Empty PlayerCreator string table')
    # One-byte font count, 44 bytes per font, then record count and a
    # payload-relative offset per record. The final offset is the payload size.
    index = 1 + 44 * data[0]
    if index + 4 > len(data):
        raise ValueError('Truncated PlayerCreator font table')
    count, = struct.unpack_from('<I', data, index)
    index += 4
    payload = index + 4 * (count + 1)
    if count == 0 or payload > len(data):
        raise ValueError('Invalid PlayerCreator string index length')
    offsets = list(struct.unpack_from(f'<{count + 1}I', data, index))
    if offsets[0] != 0 or offsets[-1] != len(data) - payload:
        raise ValueError('Invalid PlayerCreator string index bounds')

    key = TEXT_ID.encode('ascii')
    target = None
    for row, (start, end) in enumerate(zip(offsets, offsets[1:])):
        if not start < end <= offsets[-1]:
            raise ValueError('Invalid PlayerCreator string offset')
        record = data[payload + start:payload + end]
        key_end = 1 + record[0]
        if key_end + 8 > len(record) or record[key_end] != 0:
            raise ValueError('Invalid PlayerCreator string record')
        if record[1:key_end].lower() != key.lower():
            continue
        if target is not None or record[1:key_end] != key:
            raise ValueError('Ambiguous PlayerCreator save status ID')
        length, = struct.unpack_from('<H', record, key_end + 1)
        text_start = key_end + 3
        text_end = text_start + 2 * length
        # One font index and a 32-bit scale follow the UTF-16 code units.
        if text_end + 5 != len(record) or record[text_end] >= data[0]:
            raise ValueError('Invalid PlayerCreator save status record')
        text = record[text_start:text_end]
        if hashlib.sha256(text).hexdigest() != expected:
            raise ValueError('Unexpected original PlayerCreator save status text')
        status, separator, _ = text.decode('utf-16-le').partition('. ')
        if not status or not separator:
            raise ValueError('Missing PlayerCreator save status sentence boundary')
        replacement = (status + '.').encode('utf-16-le')
        target = row, payload + start + key_end + 1, payload + start + text_end, replacement

    if target is None:
        raise ValueError('Missing PlayerCreator save status ID')
    row, start, end, replacement = target
    encoded = struct.pack('<H', len(replacement) // 2) + replacement
    delta = len(encoded) - (end - start)
    for i in range(row + 1, len(offsets)):
        offsets[i] += delta
    updated_index = struct.pack(f'<{len(offsets)}I', *offsets)
    return data[:index] + updated_index + data[payload:start] + encoded + data[end:]
