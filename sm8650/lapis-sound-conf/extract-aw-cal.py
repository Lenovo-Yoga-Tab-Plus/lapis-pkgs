#!/usr/bin/env python3
"""Extract AW88461 speaker calibration records from a stock QRD_acdb_cal.acdb.

Reads the CSLU/CDLU/CDDE/CDDO/POOL chunks (AudioReach ACDB layout) and
emits q6apm loader records: apm_module_param_data {iid, pid, size, err}
followed by the payload, 8-byte aligned -- the format consumed by
q6apm_graph_load_caihong_aw_calibration() in the lapis kernel.

Record selection mirrors what stock PAL/AGM sends at graph open:
  SG 0xB0000002  DeviceRX_Speaker: default CKV records, excluding the
                 extra logger instances (0x4337/0x44D7/0x4617), with the
                 AW_SKT/AW_AFE payloads taken from the CKV keyed by
                 0xE8000000=0 (the entry stock selects for this graph).
  SG 0xB00000D5  DeviceTX_VI_TX: default CKV records (AW_VI 0x4026,
                 TDM TX 0x433A, splitter, logger).

Usage: extract-aw-cal.py QRD_acdb_cal.acdb tb520fu-aw88461-speaker-cal.bin
"""
import struct, sys

data = open(sys.argv[1], 'rb').read()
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

def ckv_records(sgid, ckv_idx, lut_idx):
    ok, ol = sg_entries(sgid)[ckv_idx]
    o2 = CH[b'CDLU'][0] + ol
    h_nk, h_ne = struct.unpack_from('<II', data, o2); o2 += 8
    esz = h_nk*4 + 12
    eo = o2 + lut_idx*esz
    od, odot, _ = struct.unpack_from('<III', data, eo+h_nk*4)
    pairs = dump_def(od)
    offs = dump_dot(odot)
    return [(iid, pid, payload(poff)) for (iid, pid), poff in zip(pairs, offs)]

# RX: default CKV records with AW payloads from CKV#1 (key 0xE8000000=0).
rx = ckv_records(0xB0000002, 0, 0)
aw_variant = {(iid, pid): pl for iid, pid, pl in ckv_records(0xB0000002, 1, 0)}
rx = [(iid, pid, aw_variant.get((iid, pid), pl)) for iid, pid, pl in rx
      if iid not in (0x4337, 0x44D7, 0x4617)]

# TX: default CKV records of the VI feedback subgraph.
tx = ckv_records(0xB00000D5, 0, 0)

out = bytearray()
for label, recs in [('RX', rx), ('TX', tx)]:
    for iid, pid, pl in recs:
        out += struct.pack('<IIII', iid, pid, len(pl), 0) + pl
        out += b'\x00' * ((-len(out)) % 8)
    print(f'{label}: {len(recs)} records')
open(sys.argv[2], 'wb').write(bytes(out))
print(f'wrote {sys.argv[2]}: {len(out)} bytes, {len(rx)+len(tx)} records')
