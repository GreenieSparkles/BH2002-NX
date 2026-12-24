import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from Crypto.Cipher import AES
from Crypto.Hash import SHA256
from Crypto.PublicKey import RSA
from Crypto.Signature import pss

ROOT = Path(__file__).resolve().parent
_dkp_env = os.environ.get("DEVKITPRO", r"C:\devkitPro" if os.name == "nt" else "/opt/devkitpro")
if os.name == "nt" and _dkp_env.startswith("/opt/"):
    _dkp_env = r"C:\devkitPro"
DEVKITPRO_BIN = Path(_dkp_env) / "tools" / "bin"
DEFAULT_KEYS = Path(os.environ.get("SWITCH_KEYS", str(ROOT / "prod.keys")))

TITLE_ID = "0100424832303000"
SDK_VERSION = 0x000C1100
KEY_AREA_KEY_2 = bytes([0x04] * 16)


def run(cmd, cwd=None):
    print("+", " ".join(str(c) for c in cmd))
    res = subprocess.run([str(c) for c in cmd], cwd=str(cwd) if cwd else None)
    if res.returncode != 0:
        sys.exit(res.returncode)


def load_keys(src_keys: Path):
    wanted = ("header_key", "key_area_key_application_00")
    found = {}
    for raw in src_keys.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = [p.strip() for p in line.split("=", 1)]
        if k in wanted:
            found[k] = bytes.fromhex(v)
    missing = [k for k in wanted if k not in found]
    if missing:
        raise RuntimeError(f"Missing required keys in {src_keys}: {missing}")
    if len(found["header_key"]) != 32 or len(found["key_area_key_application_00"]) != 16:
        raise RuntimeError("Invalid key lengths in prod.keys")
    return found


def write_npdm_json(dst: Path, title_id: str):
    npdm = {
        "name": "BH2002-NX",
        "version": "0x00000000",
        "title_id": f"0x{title_id}",
        "program_id": f"0x{title_id}",
        "title_id_range_min": f"0x{title_id}",
        "title_id_range_max": f"0x{title_id}",
        "program_id_range_min": f"0x{title_id}",
        "program_id_range_max": f"0x{title_id}",
        "main_thread_stack_size": "0x00100000",
        "main_thread_priority": 44,
        "default_cpu_id": 0,
        "process_category": 0,
        "is_retail": True,
        "pool_partition": 0,
        "is_64_bit": True,
        "address_space_type": 3,
        "optimize_memory_allocation": False,
        "filesystem_access": {
            "permissions": "0xffffffffffffffff"
        },
        "service_access": ["*"],
        "service_host": [],
        "kernel_capabilities": [
            {
                "type": "kernel_flags",
                "value": {
                    "highest_thread_priority": 59,
                    "lowest_thread_priority": 28,
                    "lowest_cpu_id": 0,
                    "highest_cpu_id": 2
                }
            },
            {
                "type": "syscalls",
                "value": {
                    "svcSetHeapSize": "0x01",
                    "svcSetMemoryPermission": "0x02",
                    "svcSetMemoryAttribute": "0x03",
                    "svcMapMemory": "0x04",
                    "svcUnmapMemory": "0x05",
                    "svcQueryMemory": "0x06",
                    "svcExitProcess": "0x07",
                    "svcCreateThread": "0x08",
                    "svcStartThread": "0x09",
                    "svcExitThread": "0x0a",
                    "svcSleepThread": "0x0b",
                    "svcGetThreadPriority": "0x0c",
                    "svcSetThreadPriority": "0x0d",
                    "svcGetThreadCoreMask": "0x0e",
                    "svcSetThreadCoreMask": "0x0f",
                    "svcGetCurrentProcessorNumber": "0x10",
                    "svcSignalEvent": "0x11",
                    "svcClearEvent": "0x12",
                    "svcMapSharedMemory": "0x13",
                    "svcUnmapSharedMemory": "0x14",
                    "svcCreateTransferMemory": "0x15",
                    "svcCloseHandle": "0x16",
                    "svcResetSignal": "0x17",
                    "svcWaitSynchronization": "0x18",
                    "svcCancelSynchronization": "0x19",
                    "svcArbitrateLock": "0x1a",
                    "svcArbitrateUnlock": "0x1b",
                    "svcWaitProcessWideKeyAtomic": "0x1c",
                    "svcSignalProcessWideKey": "0x1d",
                    "svcGetSystemTick": "0x1e",
                    "svcConnectToNamedPort": "0x1f",
                    "svcSendSyncRequest": "0x21",
                    "svcSendSyncRequestWithUserBuffer": "0x22",
                    "svcSendAsyncRequestWithUserBuffer": "0x23",
                    "svcGetProcessId": "0x24",
                    "svcGetThreadId": "0x25",
                    "svcBreak": "0x26",
                    "svcOutputDebugString": "0x27",
                    "svcReturnFromException": "0x28",
                    "svcGetInfo": "0x29",
                    "svcMapPhysicalMemory": "0x2c",
                    "svcUnmapPhysicalMemory": "0x2d",
                    "svcSetThreadActivity": "0x32",
                    "svcGetThreadContext3": "0x33",
                    "svcWaitForAddress": "0x34",
                    "svcSignalToAddress": "0x35",
                    "svcSynchronizePreemptionState": "0x36",
                    "svcCreateSession": "0x40",
                    "svcAcceptSession": "0x41",
                    "svcReplyAndReceive": "0x43",
                    "svcCreateEvent": "0x45"
                }
            },
            {"type": "min_kernel_version", "value": "0x0030"},
            {"type": "handle_table_size", "value": 512},
            {"type": "debug_flags", "value": {"allow_debug": False, "force_debug": False}},
            {"type": "application_type", "value": 1}
        ],
        "system_resource_size": "0x01000000"
    }
    dst.write_text(json.dumps(npdm, indent=2), encoding="utf-8")


# ---------------------------------------------------------------------------
# Pure-Python Switch NCA / NSP Packer (matches hacBrewPack v3.05 format)
# ---------------------------------------------------------------------------

def aes_xts_nintendo_encrypt(header_key: bytes, data: bytes, sector_size: int = 0x200) -> bytes:
    """Encrypt NCA header using AES-128-XTS with Nintendo's big-endian sector tweak."""
    assert len(header_key) == 32 and len(data) % sector_size == 0
    ecb_data = AES.new(header_key[:16], AES.MODE_ECB)
    ecb_tweak = AES.new(header_key[16:32], AES.MODE_ECB)
    out = bytearray(len(data))

    for s_idx, ofs in enumerate(range(0, len(data), sector_size)):
        tweak_int = int.from_bytes(ecb_tweak.encrypt(s_idx.to_bytes(16, "big")), "little")
        for b_ofs in range(ofs, ofs + sector_size, 16):
            t_bytes = tweak_int.to_bytes(16, "little")
            blk = bytes(a ^ b for a, b in zip(data[b_ofs:b_ofs + 16], t_bytes))
            enc = ecb_data.encrypt(blk)
            out[b_ofs:b_ofs + 16] = bytes(a ^ b for a, b in zip(enc, t_bytes))
            carry = (tweak_int >> 127) & 1
            tweak_int = ((tweak_int << 1) & ((1 << 128) - 1)) ^ (0x87 if carry else 0)
    return bytes(out)


def build_pfs0(in_dir: Path, out_file: Path) -> int:
    files = sorted([p for p in in_dir.iterdir() if p.is_file()], key=lambda p: p.name)
    entries = []
    str_table = bytearray()
    data_ofs = 0
    for f in files:
        sz = f.stat().st_size
        str_ofs = len(str_table)
        str_table.extend(f.name.encode("utf-8") + b"\x00")
        entries.append((data_ofs, sz, str_ofs, 0))
        data_ofs += sz
    padded_str_len = (len(str_table) + 0x1F) & ~0x1F
    str_table.extend(b"\x00" * (padded_str_len - len(str_table)))

    with open(out_file, "wb") as fout:
        fout.write(struct.pack("<4sIII", b"PFS0", len(files), padded_str_len, 0))
        for e in entries:
            fout.write(struct.pack("<QQII", *e))
        fout.write(str_table)
        for f in files:
            with open(f, "rb") as fin:
                shutil.copyfileobj(fin, fout, 4 * 1024 * 1024)
        return fout.tell()


def build_pfs0_hashtable(pfs0_file: Path, out_ht_file: Path, block_size: int):
    with open(pfs0_file, "rb") as fin, open(out_ht_file, "wb") as fout:
        while True:
            chunk = fin.read(block_size)
            if not chunk:
                break
            fout.write(hashlib.sha256(chunk).digest())
        ht_size = fout.tell()
        pad = 0x200 - (ht_size % 0x200)
        if pad:
            fout.write(b"\x00" * pad)
        pfs0_offset = fout.tell()

    h = hashlib.sha256()
    with open(out_ht_file, "rb") as f:
        remaining = ht_size
        while remaining > 0:
            chunk = f.read(min(remaining, 4 * 1024 * 1024))
            h.update(chunk)
            remaining -= len(chunk)
    return ht_size, pfs0_offset, h.digest()


def build_ivfc_levels(romfs_file: Path, temp_dir: Path, prefix: str):
    """Build 6 IVFC levels (lvl 5 = romfs_file padded to 0x4000, lvls 4..0 = 0x4000-block SHA-256 trees)."""
    block_size = 0x4000
    lvl_paths = [temp_dir / f"{prefix}_ivfc_lvl{i + 1}" for i in range(6)]
    lvl_paths[5] = romfs_file
    lvl_sizes = [0] * 6
    orig_romfs_size = romfs_file.stat().st_size
    lvl_sizes[5] = orig_romfs_size
    # Pad RomFS file on disk to 0x4000 boundary (matches hacBrewPack romfs_build)
    rem = orig_romfs_size % block_size
    if rem:
        with open(romfs_file, "ab") as rf:
            rf.write(b"\x00" * (block_size - rem))

    for b in range(4, -1, -1):
        with open(lvl_paths[b + 1], "rb") as fin, open(lvl_paths[b], "wb") as fout:
            while True:
                chunk = fin.read(block_size)
                if not chunk:
                    break
                fout.write(hashlib.sha256(chunk).digest())
            cur = fout.tell()
            pad = block_size - (cur % block_size)
            if pad:
                fout.write(b"\x00" * pad)
            lvl_sizes[b] = fout.tell()

    master_hash = hashlib.sha256(lvl_paths[0].read_bytes()).digest()
    lvl_offsets = [0] * 6
    for i in range(1, 6):
        lvl_offsets[i] = lvl_offsets[i - 1] + lvl_sizes[i - 1]
    return lvl_paths, lvl_sizes, lvl_offsets, master_hash


def make_pfs0_fs_header(master_hash: bytes, block_size: int, ht_size: int, pfs0_offset: int, pfs0_size: int) -> bytes:
    fs_hdr = bytearray(0x200)
    struct.pack_into("<HBBB3s", fs_hdr, 0x00, 2, 1, 2, 3, b"\x00\x00\x00")
    sb = struct.pack("<32sIIQQQQ", master_hash, block_size, 2, 0, ht_size, pfs0_offset, pfs0_size)
    fs_hdr[0x08:0x08 + len(sb)] = sb
    return bytes(fs_hdr)


def make_romfs_fs_header(lvl_offsets, lvl_sizes, master_hash: bytes) -> bytes:
    fs_hdr = bytearray(0x200)
    struct.pack_into("<HBBB3s", fs_hdr, 0x00, 2, 0, 3, 3, b"\x00\x00\x00")
    ivfc = bytearray(0xE0)
    struct.pack_into("<4sIII", ivfc, 0x00, b"IVFC", 0x20000, 0x20, 7)
    for i in range(6):
        struct.pack_into("<QQII", ivfc, 0x10 + i * 0x18, lvl_offsets[i], lvl_sizes[i], 0x0E, 0)
    ivfc[0xC0:0xE0] = master_hash
    fs_hdr[0x08:0x08 + len(ivfc)] = ivfc
    return bytes(fs_hdr)


def encrypt_section_in_place(nca_file, start_ofs: int, end_ofs: int, key: bytes):
    ctr_iv = (0).to_bytes(8, "big") + (start_ofs >> 4).to_bytes(8, "big")
    cipher = AES.new(key, AES.MODE_CTR, nonce=b"", initial_value=ctr_iv)
    chunk_sz = 4 * 1024 * 1024
    pos = start_ofs
    while pos < end_ofs:
        to_read = min(chunk_sz, end_ofs - pos)
        nca_file.seek(pos)
        buf = nca_file.read(to_read)
        enc = cipher.encrypt(buf)
        nca_file.seek(pos)
        nca_file.write(enc)
        pos += to_read


def write_pad_0x200(f):
    cur = f.tell()
    rem = cur % 0x200
    if rem:
        f.write(b"\x00" * (0x200 - rem))


def finalize_nca(nca_path: Path, header: bytearray, sections, keys: dict, rsa_key=None):
    # Encrypt sections with AES-128-CTR
    with open(nca_path, "r+b") as f:
        for start_media, end_media in sections:
            encrypt_section_in_place(f, start_media * 0x200, end_media * 0x200, KEY_AREA_KEY_2)
        f.seek(0, os.SEEK_END)
        nca_size = f.tell()

        struct.pack_into("<Q", header, 0x208, nca_size)

        # Encrypt 0x40-byte key area at 0x300..0x340 with AES-128-ECB(kaek_app_00)
        key_area = bytearray(0x40)
        key_area[0x20:0x30] = KEY_AREA_KEY_2
        enc_key_area = AES.new(keys["key_area_key_application_00"], AES.MODE_ECB).encrypt(bytes(key_area))
        header[0x300:0x340] = enc_key_area

        # Optional RSA-2048-PSS signature 2 over header[0x200:0x400] (Program NCA)
        if rsa_key is not None:
            sig = pss.new(rsa_key).sign(SHA256.new(bytes(header[0x200:0x400])))
            header[0x100:0x200] = sig

        # Encrypt entire 0xC00 header with AES-128-XTS (Nintendo tweak)
        enc_header = aes_xts_nintendo_encrypt(keys["header_key"], bytes(header))
        f.seek(0)
        f.write(enc_header)

    # Compute SHA-256 of completed NCA
    h = hashlib.sha256()
    with open(nca_path, "rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    digest = h.digest()
    ncaid = digest[:16]
    return digest, ncaid, nca_size


def patch_npdm_acid_pubkey(npdm_path: Path, rsa_key):
    data = bytearray(npdm_path.read_bytes())
    magic, = struct.unpack_from("<4s", data, 0x00)
    if magic != b"META":
        raise RuntimeError("Invalid main.npdm magic")
    acid_offset, = struct.unpack_from("<I", data, 0x78)
    pub_mod = rsa_key.n.to_bytes(256, "big")
    data[acid_offset + 0x100:acid_offset + 0x200] = pub_mod
    npdm_path.write_bytes(data)


def build_nsp_pure_python(
    title_id_hex: str,
    exefs_dir: Path,
    control_dir: Path,
    romfs_dir: Path | None,
    stage: Path,
    keys: dict,
    out_nsp: Path,
):
    tid = int(title_id_hex, 16)
    temp_dir = stage / "tmp"
    nca_dir = stage / "nca"
    temp_dir.mkdir(parents=True, exist_ok=True)
    nca_dir.mkdir(parents=True, exist_ok=True)

    # Generate RSA-2048 keypair and patch main.npdm ACID public key
    rsa_key = RSA.generate(2048, e=65537)
    patch_npdm_acid_pubkey(exefs_dir / "main.npdm", rsa_key)

    # ------------------------------------------------------------------
    # 1. Program NCA (content_type = 0)
    # ------------------------------------------------------------------
    print("[1/4] Packing Program NCA...")
    prog_path = nca_dir / "program.nca"
    prog_hdr = bytearray(0xC00)
    struct.pack_into("<4sBBBBQQ4sI", prog_hdr, 0x200, b"NCA3", 0, 0, 0, 0, 0, tid, b"\x00\x00\x00\x00", SDK_VERSION)

    exefs_pfs0 = temp_dir / "exefs.pfs0"
    exefs_ht = temp_dir / "exefs.ht"
    exefs_size = build_pfs0(exefs_dir, exefs_pfs0)
    exefs_ht_sz, exefs_pfs0_ofs, exefs_mhash = build_pfs0_hashtable(exefs_pfs0, exefs_ht, 0x10000)

    prog_sections = []
    with open(prog_path, "wb") as f:
        f.write(b"\x00" * 0xC00)
        # Section 0: ExeFS
        s0_start = 0x6
        for p in (exefs_ht, exefs_pfs0):
            with open(p, "rb") as src:
                shutil.copyfileobj(src, f, 4 * 1024 * 1024)
        write_pad_0x200(f)
        s0_end = f.tell() // 0x200
        struct.pack_into("<II8s", prog_hdr, 0x240, s0_start, s0_end, b"\x01" + b"\x00" * 7)
        fs0 = make_pfs0_fs_header(exefs_mhash, 0x10000, exefs_ht_sz, exefs_pfs0_ofs, exefs_size)
        prog_hdr[0x400:0x600] = fs0
        prog_hdr[0x280:0x2A0] = hashlib.sha256(fs0).digest()
        prog_sections.append((s0_start, s0_end))

        # Section 1: RomFS (optional)
        if romfs_dir is not None:
            romfs_bin = temp_dir / "program_romfs.bin"
            run([DEVKITPRO_BIN / "build_romfs.exe", romfs_dir, romfs_bin])
            lvl_paths, lvl_sizes, lvl_offsets, romfs_mhash = build_ivfc_levels(romfs_bin, temp_dir, "prog")
            s1_start = s0_end
            for lp in lvl_paths:
                with open(lp, "rb") as src:
                    shutil.copyfileobj(src, f, 4 * 1024 * 1024)
            write_pad_0x200(f)
            s1_end = f.tell() // 0x200
            struct.pack_into("<II8s", prog_hdr, 0x250, s1_start, s1_end, b"\x01" + b"\x00" * 7)
            fs1 = make_romfs_fs_header(lvl_offsets, lvl_sizes, romfs_mhash)
            prog_hdr[0x600:0x800] = fs1
            prog_hdr[0x2A0:0x2C0] = hashlib.sha256(fs1).digest()
            prog_sections.append((s1_start, s1_end))

    prog_hash, prog_ncaid, prog_size = finalize_nca(prog_path, prog_hdr, prog_sections, keys, rsa_key=rsa_key)
    prog_final = nca_dir / f"{prog_ncaid.hex()}.nca"
    prog_path.rename(prog_final)
    print(f"      Program NCA: {prog_final.name} ({prog_size:,} bytes)")

    # ------------------------------------------------------------------
    # 2. Control NCA (content_type = 2)
    # ------------------------------------------------------------------
    print("[2/4] Packing Control NCA...")
    ctrl_path = nca_dir / "control.nca"
    ctrl_hdr = bytearray(0xC00)
    struct.pack_into("<4sBBBBQQ4sI", ctrl_hdr, 0x200, b"NCA3", 0, 2, 0, 0, 0, tid, b"\x00\x00\x00\x00", SDK_VERSION)

    ctrl_romfs = temp_dir / "control_romfs.bin"
    run([DEVKITPRO_BIN / "build_romfs.exe", control_dir, ctrl_romfs])
    c_paths, c_sizes, c_offsets, c_mhash = build_ivfc_levels(ctrl_romfs, temp_dir, "ctrl")
    with open(ctrl_path, "wb") as f:
        f.write(b"\x00" * 0xC00)
        c0_start = 0x6
        for lp in c_paths:
            with open(lp, "rb") as src:
                shutil.copyfileobj(src, f, 4 * 1024 * 1024)
        write_pad_0x200(f)
        c0_end = f.tell() // 0x200
        struct.pack_into("<II8s", ctrl_hdr, 0x240, c0_start, c0_end, b"\x01" + b"\x00" * 7)
        cfs0 = make_romfs_fs_header(c_offsets, c_sizes, c_mhash)
        ctrl_hdr[0x400:0x600] = cfs0
        ctrl_hdr[0x280:0x2A0] = hashlib.sha256(cfs0).digest()

    ctrl_hash, ctrl_ncaid, ctrl_size = finalize_nca(ctrl_path, ctrl_hdr, [(c0_start, c0_end)], keys)
    ctrl_final = nca_dir / f"{ctrl_ncaid.hex()}.nca"
    ctrl_path.rename(ctrl_final)
    print(f"      Control NCA: {ctrl_final.name} ({ctrl_size:,} bytes)")

    # ------------------------------------------------------------------
    # 3. Meta NCA (content_type = 1) containing Application_<tid>.cnmt
    # ------------------------------------------------------------------
    print("[3/4] Packing Meta NCA...")
    cnmt_dir = temp_dir / "cnmt"
    cnmt_dir.mkdir(exist_ok=True)
    cnmt_file = cnmt_dir / f"Application_{tid:016x}.cnmt"
    cnmt_data = bytearray()
    cnmt_data.extend(struct.pack("<QIBBHHH12s", tid, 0, 0x80, 0, 0x10, 2, 0, b"\x00" * 12))
    cnmt_data.extend(struct.pack("<QII", tid + 0x800, 0, 0))
    cnmt_data.extend(prog_hash + prog_ncaid + prog_size.to_bytes(6, "little") + bytes([1, 0]))
    cnmt_data.extend(ctrl_hash + ctrl_ncaid + ctrl_size.to_bytes(6, "little") + bytes([3, 0]))
    cnmt_data.extend(b"\x00" * 0x20)
    cnmt_file.write_bytes(cnmt_data)

    meta_pfs0 = temp_dir / "meta.pfs0"
    meta_ht = temp_dir / "meta.ht"
    meta_pfs0_sz = build_pfs0(cnmt_dir, meta_pfs0)
    meta_ht_sz, meta_pfs0_ofs, meta_mhash = build_pfs0_hashtable(meta_pfs0, meta_ht, 0x1000)

    meta_path = nca_dir / "meta.nca"
    meta_hdr = bytearray(0xC00)
    struct.pack_into("<4sBBBBQQ4sI", meta_hdr, 0x200, b"NCA3", 0, 1, 0, 0, 0, tid, b"\x00\x00\x00\x00", SDK_VERSION)
    with open(meta_path, "wb") as f:
        f.write(b"\x00" * 0xC00)
        m0_start = 0x6
        for p in (meta_ht, meta_pfs0):
            with open(p, "rb") as src:
                shutil.copyfileobj(src, f, 4 * 1024 * 1024)
        write_pad_0x200(f)
        m0_end = f.tell() // 0x200
        struct.pack_into("<II8s", meta_hdr, 0x240, m0_start, m0_end, b"\x01" + b"\x00" * 7)
        mfs0 = make_pfs0_fs_header(meta_mhash, 0x1000, meta_ht_sz, meta_pfs0_ofs, meta_pfs0_sz)
        meta_hdr[0x400:0x600] = mfs0
        meta_hdr[0x280:0x2A0] = hashlib.sha256(mfs0).digest()

    _, meta_ncaid, meta_size = finalize_nca(meta_path, meta_hdr, [(m0_start, m0_end)], keys)
    meta_final = nca_dir / f"{meta_ncaid.hex()}.cnmt.nca"
    meta_path.rename(meta_final)
    print(f"      Meta NCA:    {meta_final.name} ({meta_size:,} bytes)")

    # ------------------------------------------------------------------
    # 4. Final NSP (PFS0 containing all 3 NCAs)
    # ------------------------------------------------------------------
    print("[4/4] Building final NSP...")
    out_nsp.parent.mkdir(parents=True, exist_ok=True)
    nsp_size = build_pfs0(nca_dir, out_nsp)
    print(f"[OK] Built NSP: {out_nsp} ({nsp_size:,} bytes)")


def main():
    ap = argparse.ArgumentParser(description="Build installable Switch NSP for Beach Head 2002 (BH2002-NX)")
    ap.add_argument("--elf", type=Path, default=ROOT / "build" / "BH2002-NX.elf")
    ap.add_argument("--icon", type=Path, default=ROOT / "icon.jpg")
    ap.add_argument("--data", type=Path, default=ROOT / "release" / "switch" / "BH2002-NX" / "data")
    ap.add_argument("--out", type=Path, default=ROOT / "release" / "BeachHead2002-NX.nsp")
    ap.add_argument("--title", default="Beach Head 2002")
    ap.add_argument("--author", default="Bonano")
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--titleid", default=TITLE_ID)
    ap.add_argument("--no-romfs", action="store_true", help="Build clean NSP without bundled Steam data/ (reads from SD card)")
    ap.add_argument("--keys", type=Path, default=DEFAULT_KEYS)
    args = ap.parse_args()

    if not args.elf.exists():
        raise FileNotFoundError(f"ELF not found: {args.elf}. Run build_switch.py first.")
    if not args.icon.exists():
        raise FileNotFoundError(f"Icon not found: {args.icon}")
    if not args.keys.exists():
        raise FileNotFoundError(f"prod.keys not found: {args.keys}")

    keys = load_keys(args.keys)

    stage = ROOT / "build" / "nsp_stage"
    if stage.exists():
        shutil.rmtree(stage)
    exefs = stage / "exefs"
    control = stage / "control"
    exefs.mkdir(parents=True)
    control.mkdir(parents=True)

    try:
        # 1. ELF -> NSO (exefs/main)
        run([DEVKITPRO_BIN / "elf2nso.exe", args.elf, exefs / "main"])

        # 2. NPDM (exefs/main.npdm)
        npdm_json = stage / "npdm.json"
        write_npdm_json(npdm_json, args.titleid)
        run([DEVKITPRO_BIN / "npdmtool.exe", npdm_json, exefs / "main.npdm"])

        # 3. Control NACP + Icon
        run([
            DEVKITPRO_BIN / "nacptool.exe", "--create",
            args.title, args.author, args.version,
            control / "control.nacp",
            f"--titleid={args.titleid}",
        ])
        shutil.copy2(args.icon, control / "icon_AmericanEnglish.dat")

        # 4. Optional RomFS with game data/
        romfs = None
        if not args.no_romfs:
            if not args.data.exists():
                raise FileNotFoundError(f"Data directory not found: {args.data}")
            romfs = stage / "romfs"
            shutil.copytree(args.data, romfs / "data")

        # 5. Pack NCAs + NSP natively in Python
        build_nsp_pure_python(args.titleid, exefs, control, romfs, stage, keys, args.out)
    finally:
        if stage.exists():
            shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    main()
