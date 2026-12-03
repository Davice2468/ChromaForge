#!/usr/bin/env python3
"""Verifies the structural integrity of a compiled After Effects plug-in.

Checks the PE headers, the exported entry point, the PiPL resource (type, id and
required properties) and prints SHA-256 checksums.
"""
import hashlib
import struct
import sys
from pathlib import Path


def u16(data, off):
    return struct.unpack_from("<H", data, off)[0]


def u32(data, off):
    return struct.unpack_from("<I", data, off)[0]


def parse_pe(path):
    data = path.read_bytes()
    if data[:2] != b"MZ":
        raise SystemExit("not a PE file")
    pe_off = u32(data, 0x3C)
    if data[pe_off:pe_off + 4] != b"PE\0\0":
        raise SystemExit("missing PE signature")
    machine = u16(data, pe_off + 4)
    section_count = u16(data, pe_off + 6)
    opt_size = u16(data, pe_off + 20)
    opt_off = pe_off + 24
    magic = u16(data, opt_off)
    is_64 = magic == 0x20B
    if not is_64:
        raise SystemExit("expected a 64-bit PE (x64) plug-in")
    num_dirs = u32(data, opt_off + 108)
    dir_off = opt_off + 112
    dirs = []
    for i in range(num_dirs):
        rva, size = struct.unpack_from("<II", data, dir_off + i * 8)
        dirs.append((rva, size))
    sections = []
    sec_off = opt_off + opt_size
    for i in range(section_count):
        base = sec_off + i * 40
        name = data[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
        vsize = u32(data, base + 8)
        vaddr = u32(data, base + 12)
        rawsize = u32(data, base + 16)
        rawptr = u32(data, base + 20)
        sections.append({"name": name, "vaddr": vaddr, "vsize": vsize,
                         "rawsize": rawsize, "rawptr": rawptr})
    return data, machine, dirs, sections


def rva_to_off(sections, rva):
    for s in sections:
        if s["vaddr"] <= rva < s["vaddr"] + max(s["vsize"], s["rawsize"]):
            return s["rawptr"] + (rva - s["vaddr"])
    return None


def read_exports(data, sections, dirs):
    if not dirs or dirs[0][0] == 0:
        return []
    off = rva_to_off(sections, dirs[0][0])
    if off is None:
        return []
    name_count = u32(data, off + 24)
    names_rva = u32(data, off + 32)
    names_off = rva_to_off(sections, names_rva)
    if names_off is None:
        return []
    out = []
    for i in range(name_count):
        name_rva = u32(data, names_off + i * 4)
        name_off = rva_to_off(sections, name_rva)
        if name_off is None:
            continue
        end = data.index(b"\0", name_off)
        out.append(data[name_off:end].decode("ascii", "replace"))
    return out


def read_resources(data, sections, dirs):
    if len(dirs) < 3 or dirs[2][0] == 0:
        return {}
    base = rva_to_off(sections, dirs[2][0])
    if base is None:
        return {}
    root = base + (dirs[2][0] & 0)
    # dirs[2][0] is an RVA; the resource directory structure is section relative.
    root = base

    def walk(off, depth, path):
        out = {}
        named = u16(data, off + 12)
        ids = u16(data, off + 14)
        for i in range(named + ids):
            entry = off + 16 + i * 8
            name_or_id = u32(data, entry)
            target = u32(data, entry + 4)
            label = ("#" + str(name_or_id & 0xFFFF)) if name_or_id & 0x80000000 else name_or_id
            if name_or_id & 0x80000000:
                str_off = root + (name_or_id & 0x7FFFFFFF)
                length = u16(data, str_off)
                label = data[str_off + 2:str_off + 2 + length * 2].decode("utf-16-le", "replace")
            if target & 0x80000000:
                out.update(walk(root + (target & 0x7FFFFFFF), depth + 1, path + [label]))
            else:
                leaf_off = root + target
                data_rva = u32(data, leaf_off)
                size = u32(data, leaf_off + 4)
                data_off = rva_to_off(sections, data_rva)
                if data_off is not None:
                    out[tuple(path + [label])] = data[data_off:data_off + size]
        return out

    return walk(root, 0, [])


def parse_pipl(blob):
    """Decodes the PiPL property list into {name: bytes}.

    Layout produced by Adobe's PiPLtool: uint16 version, uint32 current version,
    uint32 property count, then per property: fourcc (byte reversed), 4 reserved
    bytes, uint32 length, payload padded to an even length.
    """
    props = {}
    version = struct.unpack_from("<H", blob, 0)[0]
    count = struct.unpack_from("<I", blob, 6)[0]
    i = 10
    for _ in range(count):
        # 4 byte '8BIM' marker, fourcc id, 4 reserved bytes, uint32 length, payload.
        fourcc = blob[i + 4:i + 8][::-1].decode("ascii", "replace")
        length = struct.unpack_from("<I", blob, i + 12)[0]
        payload = blob[i + 16:i + 16 + length]
        props[fourcc] = payload
        i += 16 + ((length + 3) & ~3)
    props["__version"] = struct.pack("<H", version)
    return props


def main():
    path = Path(sys.argv[1] if len(sys.argv) > 1 else "dist/ChromaForge.aex")
    data, machine, dirs, sections = parse_pe(path)
    print(f"file        : {path}")
    print(f"size        : {len(data)} bytes")
    print(f"machine     : 0x{machine:04x} (AMD64 = 0x8664)")
    print(f"sections    : {', '.join(s['name'] for s in sections)}")

    exports = read_exports(data, sections, dirs)
    print(f"exports     : {exports}")
    if "EffectMain" not in exports:
        raise SystemExit("FAIL: EffectMain is not exported")

    resources = read_resources(data, sections, dirs)
    types = sorted({str(k[0]) for k in resources})
    print(f"resources   : {types}")

    pipl_key = next((k for k in resources if k[0].upper() == "PIPL"), None)
    if pipl_key is None:
        raise SystemExit("FAIL: no 'PiPL' resource found")
    print(f"PiPL id     : {pipl_key[1]}")
    props = parse_pipl(resources[pipl_key])
    print(f"PiPL props  : {sorted(props)}")

    required = ["kind", "name", "catg", "8664", "ePVR", "eSVR", "eVER", "eINF",
                "eGLO", "eGL2", "eMNA", "aeFL"]
    missing = [r for r in required if r not in props]

    def text(key):
        raw = props.get(key, b"")
        if not raw:
            return ""
        length = raw[0]
        return raw[1:1 + length].decode("ascii", "replace")

    if missing:
        raise SystemExit(f"FAIL: missing PiPL properties {missing}")
    print(f"match name  : {text('eMNA')}")
    print(f"effect name : {text('name')}")
    print(f"category    : {text('catg')}")
    out_flags = struct.unpack_from("<I", props["eGLO"], 0)[0] if len(props["eGLO"]) >= 4 else 0
    out_flags2 = struct.unpack_from("<I", props["eGL2"], 0)[0] if len(props["eGL2"]) >= 4 else 0
    code = props.get("8664", b"").split(b"\0", 1)[0].decode("ascii", "replace")
    print(f"entry point : {code}")
    print(f"out flags   : 0x{out_flags:08x}  out flags 2: 0x{out_flags2:08x}")
    version = struct.unpack_from("<I", props["eVER"], 0)[0] if len(props["eVER"]) >= 4 else 0
    major = (((version >> 19) & 0x7) + (((version >> 26) & 0xF) << 3))
    minor = (version >> 15) & 0xF
    stage = (version >> 9) & 0x3
    build = version & 0x1FF
    print(f"version     : {version} = {major}.{minor} stage {stage} build {build}")
    if code != "EffectMain":
        raise SystemExit(f"FAIL: unexpected entry point {code!r}")
    if not out_flags & 0x02000000:
        raise SystemExit("FAIL: PF_OutFlag_DEEP_COLOR_AWARE missing from PiPL")

    sha = hashlib.sha256(data).hexdigest()
    print(f"sha256      : {sha}")
    print("OK: PiPL, entry point and resource section are valid")


if __name__ == "__main__":
    main()
