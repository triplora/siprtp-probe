#!/usr/bin/env python3
"""PCap with G.711 (8kHz) + Opus (48kHz) streams sharing one call."""
import struct
from scapy.all import Ether, IP, UDP, Raw, PcapWriter

BASE = 1_700_000_000.0
SSRC_G711 = 111111111   # 0x069FA347
SSRC_OPUS = 222222222   # 0x0D3E8B1E
FRAME_MS = 20
SAMPLES_G711 = 8000 * FRAME_MS // 1000    # 160
SAMPLES_OPUS = 48000 * FRAME_MS // 1000   # 960

SDP = (
    "v=0\r\n"
    "o=- 12345 67890 IN IP4 10.0.0.1\r\n"
    "m=audio 16384 RTP/AVP 0\r\n"
    "a=rtpmap:0 PCMU/8000\r\n"
    f"a=ssrc:{SSRC_G711} cname:g711-stream\r\n"
    "m=audio 16386 RTP/AVP 111\r\n"
    "a=rtpmap:111 opus/48000/2\r\n"
    f"a=ssrc:{SSRC_OPUS} cname:opus-stream\r\n"
)

def sip(msg: str, body: str, t: float):
    hdr = (f"{msg}\r\nContent-Type: application/sdp\r\n"
           f"Content-Length: {len(body)}\r\n\r\n") if body else msg + "\r\n\r\n"
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=5060, dport=5060) / Raw((hdr + body).encode())
    p.time = BASE + t
    return p

def rtp(seq, ts, t, ssrc, sport):
    hdr = struct.pack("!BBHII", 0x80, 0x00, seq, ts, ssrc)
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=sport, dport=sport) / Raw(hdr + b"\x00" * 40)
    p.time = BASE + t
    return p

def build(path: str):
    pkts = [
        sip("INVITE sip:bob@biloxi.com SIP/2.0\r\nCall-ID: mixed-001@test\r\nCSeq: 1 INVITE", SDP, 0.0),
        sip("SIP/2.0 200 OK\r\nCall-ID: mixed-001@test\r\nCSeq: 1 INVITE", "", 0.300),
    ]
    for i in range(100):
        if i == 50:
            continue                                   # 1 lost per stream
        arrival = 0.4 + i * 0.020 + ((i % 5) - 2) * 0.001   # +/-2ms jitter
        pkts.append(rtp(1000 + i, i * SAMPLES_G711, arrival, SSRC_G711, 16384))
        pkts.append(rtp(2000 + i, i * SAMPLES_OPUS, arrival, SSRC_OPUS, 16386))
        if i == 60:                                    # 1 dupe per stream
            pkts.append(rtp(1000 + i, i * SAMPLES_G711, arrival + 0.002, SSRC_G711, 16384))
            pkts.append(rtp(2000 + i, i * SAMPLES_OPUS, arrival + 0.002, SSRC_OPUS, 16386))
    pkts.sort(key=lambda p: p.time)
    with PcapWriter(path) as w:
        w.write(pkts)

if __name__ == "__main__":
    import sys
    out = sys.argv[1] if len(sys.argv) > 1 else "mixed_codec.pcap"
    build(out)
    print(f"wrote {out}")
