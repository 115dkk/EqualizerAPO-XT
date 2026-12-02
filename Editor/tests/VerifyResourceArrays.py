"""Compare host-tested qrc arrays with the Android library inside the APK.

Usage: python3 -I VerifyResourceArrays.py host-qrc.o unstripped-Editor.so packaged-Editor.so
The packaged library may be stripped; locate its bytes using the unstripped
library's virtual addresses and its own LOAD segments, not file offsets.
"""
import hashlib
from pathlib import Path
import struct
import sys

NAMES = ("qt_resource_data", "qt_resource_name", "qt_resource_struct")


def read_elf(path):
    data = Path(path).read_bytes()
    if data[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"Expected a little-endian ELF64 file: {path}")
    return data


def resource_symbols(data):
    offset = struct.unpack_from("<Q", data, 40)[0]
    entry_size, count = struct.unpack_from("<HH", data, 58)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, offset + i * entry_size) for i in range(count)]
    found = {}
    for section in sections:
        if section[1] != 2:  # SHT_SYMTAB
            continue
        strings_section = sections[section[6]]
        strings = data[strings_section[4]:strings_section[4] + strings_section[5]]
        for pos in range(section[4], section[4] + section[5], section[9]):
            name_at, _, _, section_index, address, size = struct.unpack_from("<IBBHQQ", data, pos)
            name = strings[name_at:strings.index(b"\0", name_at)].decode("ascii")
            for resource in NAMES:
                if not name.endswith(resource) or not size:
                    continue
                storage = sections[section_index]
                file_offset = storage[4] + address - storage[3]
                if resource in found:
                    raise ValueError(f"Duplicate resource array: {resource}")
                found[resource] = (address, data[file_offset:file_offset + size])
    if set(found) != set(NAMES):
        raise ValueError(f"Missing qrc arrays: {set(NAMES) - set(found)}")
    return found


def loaded_bytes(data, address, size):
    offset = struct.unpack_from("<Q", data, 32)[0]
    entry_size, count = struct.unpack_from("<HH", data, 54)
    for i in range(count):
        kind, _, file_offset, virtual_address, _, file_size, _, _ = struct.unpack_from(
            "<IIQQQQQQ", data, offset + i * entry_size)
        if kind == 1 and virtual_address <= address and address + size <= virtual_address + file_size:
            start = file_offset + address - virtual_address
            return data[start:start + size]
    raise ValueError("Resource array is outside the packaged LOAD segments")


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    host = resource_symbols(read_elf(sys.argv[1]))
    android = resource_symbols(read_elf(sys.argv[2]))
    packaged = read_elf(sys.argv[3])
    for name in NAMES:
        address, expected = android[name]
        actual = loaded_bytes(packaged, address, len(expected))
        if host[name][1] != expected or actual != expected:
            raise ValueError(f"Resource array differs: {name}")
        print(f"{name}: {len(actual)} bytes, SHA256 {hashlib.sha256(actual).hexdigest()}, identical")
    print("All three APK resource arrays match the host-tested resources.")


if __name__ == "__main__":
    main()
