#!/usr/bin/env python3
"""Extract AW88461 speaker calibration records from a stock QRD_acdb_cal.acdb.

Reads the CSLU/CDLU/CDDE/CDDO/POOL chunks (AudioReach ACDB layout) and
emits q6apm loader records: apm_module_param_data {iid, pid, size, err}
followed by the payload, 8-byte aligned -- the format consumed by
q6apm_graph_load_caihong_aw_calibration() in the lapis kernel.

Record selection mirrors what stock PAL/AGM (`libar-pal.so`
`PayloadBuilder::populateAwCalKeyVector` / `ResourceManager::setAwinicSpkMode`)
sends at graph open for normal playback (`AUDIO_MODE_NORMAL`, with
`speaker_protection_enabled=1`):
  SG 0xB0000002  DeviceRX_Speaker: default CKV records, excluding the
                 extra logger instances (0x4337/0x44D7/0x4617), with the
                 AW_SKT/AW_AFE payloads taken from CKV#1 LUT[1] keyed by
                 0xE8000000=1 (AUDIO_MODE_NORMAL: AW_SKT enabled, 0 dB
                 per-speaker pre-gain; key 0xE8000000=0 is the -12 dB
                 unprotected/safe fallback).
  SG 0xB00000D5  DeviceTX_VI_TX (optional, --include-tx): default CKV
                 records (AW_VI 0x4026, TDM TX 0x433A, splitter, logger).

Usage: extract-aw-cal.py [--include-tx] QRD_acdb_cal.acdb tb520fu-aw88461-speaker-cal.bin
"""
import argparse, struct, sys

ap = argparse.ArgumentParser(description="Extract TB520FU AW88461 speaker calibration")
ap.add_argument("--include-tx", action="store_true",
                help="also append SG 0xB00000D5 TX VI-sense records")
ap.add_argument("acdb", help="path to stock QRD_acdb_cal.acdb")
ap.add_argument("out", help="output firmware path")
args = ap.parse_args()

data = open(args.acdb, 'rb').read()
CH = {}
off = 12
while off + 8 <= len(data):
    cid, size = struct.unpack_from('<II', data, off)
    CH[data[off:off+4]] = (off+8, size)
    off += 8 + size

def u32(o): return struct.unpack_from('<I', data, o)[0]

def sg_entries(sgid):
    o = CH[b'CSLU'][0] + 4  # skip num_subgraph
    while True:
        sid, n = struct.unpack_from('<II', data, o); o += 8
        ents = [struct.unpack_from('<II', data, o+8*i) for i in range(n)]
        o += 8*n
        if sid == sgid:
            return ents

def dump_def(roff):
    o = CH[b'CDDE'][0] + roff
    n = u32(o); o += 4
    return [struct.unpack_from('<II', data, o+8*i) for i in range(n)]

def dump_dot(roff):
    o = CH[b'CDDO'][0] + roff
    n = u32(o); o += 4
    return [u32(o+4*i) for i in range(n)]

def payload(pooloff):
    base = CH[b'POOL'][0] + pooloff
    sz = u32(base)
    return data[base+4:base+4+sz]

def ckv_records(sgid, ckv_idx, lut_idx, expected_keys=None):
    ok, ol = sg_entries(sgid)[ckv_idx]
    o2 = CH[b'CDLU'][0] + ol
    h_nk, h_ne = struct.unpack_from('<II', data, o2); o2 += 8
    esz = h_nk*4 + 12
    eo = o2 + lut_idx*esz
    kvals = [u32(eo+4*j) for j in range(h_nk)]
    if expected_keys is not None and kvals != expected_keys:
        raise ValueError(f'SG 0x{sgid:08X} CKV#{ckv_idx} LUT[{lut_idx}] keys={kvals}, expected {expected_keys}')
    od, odot, _ = struct.unpack_from('<III', data, eo+h_nk*4)
    pairs = dump_def(od)
    offs = dump_dot(odot)
    return [(iid, pid, payload(poff)) for (iid, pid), poff in zip(pairs, offs)]

# RX: default CKV records with AW payloads from CKV#1 LUT[1] (key 0xE8000000=1,
# stock AUDIO_MODE_NORMAL: AW_SKT enabled, 0 dB per-speaker pre-gain).
rx = ckv_records(0xB0000002, 0, 0)
aw_variant = {(iid, pid): pl for iid, pid, pl in ckv_records(0xB0000002, 1, 1, expected_keys=[1])}
rx = [(iid, pid, aw_variant.get((iid, pid), pl)) for iid, pid, pl in rx
      if iid not in (0x4337, 0x44D7, 0x4617)]

sections = [('RX', rx)]
if args.include_tx:
    # TX: default CKV records of the VI feedback subgraph.
    sections.append(('TX', ckv_records(0xB00000D5, 0, 0)))

out = bytearray()
total_recs = 0
for label, recs in sections:
    for iid, pid, pl in recs:
        out += struct.pack('<IIII', iid, pid, len(pl), 0) + pl
        out += b'\x00' * ((-len(out)) % 8)
    total_recs += len(recs)
    print(f'{label}: {len(recs)} records')
open(args.out, 'wb').write(bytes(out))
print(f'wrote {args.out}: {len(out)} bytes, {total_recs} records')
