#!/usr/bin/env python3
"""Generate a pcap with SDP bodies to test SDP parsing and L3 hashing."""
import struct
from scapy.all import Ether, IP, UDP, Raw, PcapWriter

BASE = 1_700_000_000.0
SSRC = 0x12345678  # 305419896

def sip_with_sdp(msg: str, sdp_body: str, t: float):
    header = f"{msg}\r\nContent-Type: application/sdp\r\nContent-Length: {len(sdp_body)}\r\n\r\n"
    payload = header.encode() + sdp_body.encode()
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=5060, dport=5060) / Raw(payload)
    p.time = BASE + t
    return p

def rtp(seq: int, ts: int, t: float, ssrc=SSRC):
    hdr = struct.pack("!BBHII", 0x80, 0x00, seq, ts, ssrc)
    p = Ether() / IP(src="10.0.0.1", dst="10.0.0.2") / \
        UDP(sport=16384, dport=16384) / Raw(hdr + b"\x00" * 160)
    p.time = BASE + t
    return p

def build(path: str):
    sdp_invite = (
        "v=0\r\n"
        "o=- 12345 67890 IN IP4 10.0.0.1\r\n"
        "m=audio 16384 RTP/AVP 111\r\n"
        "a=rtpmap:111 opus/48000/2\r\n"
        f"a=ssrc:{SSRC} cname:user@host\r\n"
    )
    sdp_ok = (
        "v=0\r\n"
        "o=- 12345 67890 IN IP4 10.0.0.2\r\n"
        "m=audio 16386 RTP/AVP 111\r\n"
        "a=rtpmap:111 opus/48000/2\r\n"
    )

    pkts = [
        sip_with_sdp("INVITE sip:bob@biloxi.com SIP/2.0\r\nCall-ID: sdp-call-001@test\r\nCSeq: 1 INVITE", sdp_invite, 0.0),
        sip_with_sdp("SIP/2.0 200 OK\r\nCall-ID: sdp-call-001@test\r\nCSeq: 1 INVITE", sdp_ok, 0.300),
        sip_with_sdp("ACK sip:bob@biloxi.com SIP/2.0\r\nCall-ID: sdp-call-001@test\r\nCSeq: 1 ACK", "", 0.310),
    ]
    
    # 100 RTP packets, Opus at 48kHz -> 20ms frames -> 960 samples per frame
    for i in range(100):
        if i == 50: continue  # 1 lost packet
        arrival = 0.4 + i * 0.020 + ((i % 5) - 2) * 0.001  # +/-2ms jitter
        pkts.append(rtp(1000 + i, i * 960, arrival))  # 960 samples per packet for 48kHz
        if i == 60:
            pkts.append(rtp(1000 + i, i * 960, arrival + 0.002))  # 1 dupe
            
    pkts.sort(key=lambda p: p.time)
    with PcapWriter(path) as w:
        w.write(pkts)

if __name__ == "__main__":
    import sys
    out = sys.argv[1] if len(sys.argv) > 1 else "sdp_sample.pcap"
    build(out)
    print(f"wrote {out}")
