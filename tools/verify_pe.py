#!/usr/bin/env python3
"""Verifies Windows PE headers & embedded resources (Icon, VersionInfo, Manifest, GUI subsystem)."""

from __future__ import annotations

import argparse
import pathlib
import struct
import sys


def rva_to_offset(rva: int, sections: list[tuple[int, int, int, int]]) -> int | None:
    for vaddr, vsize, raw_ptr, raw_size in sections:
        span = max(vsize, raw_size)
        if vaddr <= rva < vaddr + span:
            return raw_ptr + (rva - vaddr)
    return None


def parse_pe_resources(data: bytes) -> tuple[int, dict[int, list[bytes]]]:
    if len(data) < 0x100 or data[:2] != b"MZ":
        raise ValueError("Not a valid MZ/PE binary")
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_off : pe_off + 4] != b"PE\0\0":
        raise ValueError("Missing PE signature")

    num_sections = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic == 0x20B:  # PE32+
        subsystem = struct.unpack_from("<H", data, opt_off + 68)[0]
        rsrc_rva, rsrc_size = struct.unpack_from("<II", data, opt_off + 112 + 2 * 8)
    elif magic == 0x10B:  # PE32
        subsystem = struct.unpack_from("<H", data, opt_off + 68)[0]
        rsrc_rva, rsrc_size = struct.unpack_from("<II", data, opt_off + 96 + 2 * 8)
    else:
        raise ValueError(f"Unsupported PE optional magic: 0x{magic:X}")

    sec_off = opt_off + opt_size
    sections: list[tuple[int, int, int, int]] = []
    for i in range(num_sections):
        off = sec_off + i * 40
        vsize, vaddr, raw_size, raw_ptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append((vaddr, vsize, raw_ptr, raw_size))

    resources: dict[int, list[bytes]] = {}
    if rsrc_rva == 0 or rsrc_size == 0:
        return subsystem, resources
    rsrc_base = rva_to_offset(rsrc_rva, sections)
    if rsrc_base is None:
        return subsystem, resources

    def walk_dir(dir_off: int, depth: int, res_type: int | None) -> None:
        if dir_off + 16 > len(data):
            return
        n_named, n_id = struct.unpack_from("<HH", data, dir_off + 12)
        for idx in range(n_named + n_id):
            ent_off = dir_off + 16 + idx * 8
            if ent_off + 8 > len(data):
                break
            name_or_id, data_or_sub = struct.unpack_from("<II", data, ent_off)
            cur_type = name_or_id if depth == 0 else res_type
            if data_or_sub & 0x80000000:
                walk_dir(rsrc_base + (data_or_sub & 0x7FFFFFFF), depth + 1, cur_type)
            else:
                leaf_off = rsrc_base + data_or_sub
                if leaf_off + 16 <= len(data) and cur_type is not None:
                    d_rva, d_size, _, _ = struct.unpack_from("<IIII", data, leaf_off)
                    d_off = rva_to_offset(d_rva, sections)
                    if d_off is not None and d_off + d_size <= len(data):
                        resources.setdefault(cur_type, []).append(data[d_off : d_off + d_size])

    walk_dir(rsrc_base, 0, None)
    return subsystem, resources


def verify_binary(exe_path: pathlib.Path, expected_version: str, expect_rcdata: bool) -> list[str]:
    errors: list[str] = []
    data = exe_path.read_bytes()
    subsystem, res = parse_pe_resources(data)

    if subsystem != 2:
        errors.append(f"Expected WINDOWS_GUI subsystem (2), got {subsystem}")

    # RT_GROUP_ICON = 14
    grp_icons = res.get(14, [])
    if not grp_icons:
        errors.append("Missing RT_GROUP_ICON (#14) embedded icon resource")
    else:
        blob = grp_icons[0]
        if len(blob) >= 6:
            _, res_type, count = struct.unpack_from("<HHH", blob, 0)
            if res_type != 1 or count < 5:
                errors.append(f"Expected multi-size RT_GROUP_ICON (>=5 sizes), got type={res_type} count={count}")
            else:
                dims = set()
                for i in range(count):
                    off = 6 + i * 14
                    if off + 14 <= len(blob):
                        w, h = blob[off], blob[off + 1]
                        dims.add((256 if w == 0 else w, 256 if h == 0 else h))
                for req in ((16, 16), (32, 32), (48, 48), (256, 256)):
                    if req not in dims:
                        errors.append(f"Icon missing required resolution {req[0]}x{req[1]} (found {sorted(dims)})")

    # RT_VERSION = 16
    ver_blobs = res.get(16, [])
    if not ver_blobs:
        errors.append("Missing RT_VERSION (#16) VS_VERSION_INFO resource")
    else:
        ver_u16 = expected_version.encode("utf-16le")
        if ver_u16 not in ver_blobs[0]:
            errors.append(f"VS_VERSION_INFO does not contain expected version '{expected_version}'")

    # RT_MANIFEST = 24
    man_blobs = res.get(24, [])
    if not man_blobs or b"PerMonitorV2" not in man_blobs[0]:
        errors.append("Missing PerMonitorV2 RT_MANIFEST (#24) resource")

    # RT_RCDATA = 10 (for Setup payload)
    if expect_rcdata:
        rcdata = res.get(10, [])
        if not rcdata or len(rcdata[0]) < 100 * 1024 or rcdata[0][:2] != b"MZ":
            errors.append("Installer missing valid embedded GlassNote.exe RT_RCDATA payload")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify GlassNote PE icon, version, manifest, and payload resources")
    parser.add_argument("exe", type=pathlib.Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--expect-payload", action="store_true")
    args = parser.parse_args()

    errs = verify_binary(args.exe, args.version, args.expect_payload)
    if errs:
        for e in errs:
            print(f"[PE-VERIFY FAIL] {args.exe.name}: {e}", file=sys.stderr)
        return 1
    print(f"verify_pe OK: {args.exe.name} (GUI, multi-size icon, version={args.version}, PerMonitorV2)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
