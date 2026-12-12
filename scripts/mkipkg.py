#!/usr/bin/env python3
"""Create a version-1 IronOS package archive."""

import argparse
import pathlib
import re
import struct
import zlib

MAGIC = b"IPKG\r\n\x1a\n"
HEADER = struct.Struct("<8sII64s32sI")
RECORD = struct.Struct("<III64s")
MAX_FILES = 8
MAX_PACKAGE_SIZE = 4 * 1024 * 1024
SAFE_COMPONENT = re.compile(r"[A-Za-z0-9._+-]+\Z")


def fixed_field(value, size, label):
    encoded = value.encode("ascii")
    if not encoded or len(encoded) >= size or not SAFE_COMPONENT.fullmatch(value):
        raise ValueError(f"invalid {label}: {value!r}")
    return encoded + bytes(size - len(encoded))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--output", required=True, type=pathlib.Path)
    parser.add_argument("--bin", action="append", default=[], type=pathlib.Path)
    parser.add_argument("--lib", action="append", default=[], type=pathlib.Path)
    args = parser.parse_args()

    try:
        package_name = fixed_field(args.name, 64, "package name")
        package_version = fixed_field(args.version, 32, "package version")
        inputs = [(1, path) for path in args.bin]
        inputs.extend((2, path) for path in args.lib)
        if not inputs or len(inputs) > MAX_FILES:
            raise ValueError(f"provide 1..{MAX_FILES} files")

        records = []
        payload = bytearray()
        names = set()
        for kind, path in inputs:
            name = path.name
            fixed_name = fixed_field(name, 64, "file name")
            key = (kind, name)
            if key in names:
                raise ValueError(f"duplicate package entry: {name}")
            names.add(key)
            data = path.read_bytes()
            if not data:
                raise ValueError(f"empty package entry: {path}")
            checksum = zlib.crc32(data) & 0xFFFFFFFF
            records.append(RECORD.pack(kind, len(data), checksum, fixed_name))
            payload.extend(data)

        size = HEADER.size + len(records) * RECORD.size + len(payload)
        if size > MAX_PACKAGE_SIZE:
            raise ValueError(f"archive is too large ({size} bytes)")
        header = HEADER.pack(MAGIC, 1, len(records), package_name,
                             package_version, len(payload))
        args.output.write_bytes(header + b"".join(records) + payload)
    except (OSError, UnicodeError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
