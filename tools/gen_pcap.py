#!/usr/bin/env python3
"""Generate a deterministic SIP + RTP pcap for golden tests."""
import struct
from scapy.all import Ether, IP, UDP, Raw, PcapWriter

BASE = 1_700_000_000.0
SSRC = 0x12345678

def sip(msg: str, t: float):
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=5060, dport=5060) / Raw(msg.encode())
    p.time = BASE + t
    return p

def rtp(seq: int, ts: int, t: float):
    hdr = struct.pack("!BBHII", 0x80, 0x00, seq, ts, SSRC)
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=16384, dport=16384) / Raw(hdr + b"\x00" * 160)
    p.time = BASE + t
    return p

def build(path: str):
    pkts = [
        sip("INVITE sip:bob@biloxi.com SIP/2.0\r\nCall-ID: call-001@test\r\n"
            "CSeq: 1 INVITE\r\n\r\n", 0.0),
        sip("SIP/2.0 200 OK\r\nCall-ID: call-001@test\r\n"
            "CSeq: 1 INVITE\r\n\r\n", 0.300),
        sip("ACK sip:bob@biloxi.com SIP/2.0\r\nCall-ID: call-001@test\r\n"
            "CSeq: 1 ACK\r\n\r\n", 0.310),
    ]
    for i in range(100):
        if i == 50:
            continue                                  # 1 lost packet
        arrival = 0.4 + i * 0.020 + ((i % 5) - 2) * 0.001  # +/-2ms jitter
        pkts.append(rtp(1000 + i, i * 160, arrival))
        if i == 60:
            pkts.append(rtp(1000 + i, i * 160, arrival + 0.002))  # 1 dupe
    pkts.sort(key=lambda p: p.time)
    with PcapWriter(path) as w:
        w.write(pkts)

if __name__ == "__main__":
    import sys
    out = sys.argv[1] if len(sys.argv) > 1 else "sample.pcap"
    build(out)
    print(f"wrote {out}")
