import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import gen_sdp_pcap

BIN = os.environ.get("SIPRTP_BIN", "build/siprtp-probe")

def test_sdp_golden(tmp_path):
    pcap = tmp_path / "sdp_golden.pcap"
    gen_sdp_pcap.build(str(pcap))
    out = subprocess.run([BIN, "--pcap", str(pcap)],
                         capture_output=True, text=True, check=True)
    data = json.loads(out.stdout)

    assert len(data["calls"]) == 1
    call = data["calls"][0]
    assert call["call_id"] == "sdp-call-001@test"
    assert abs(call["setup_ms"] - 300.0) < 5.0

    assert len(data["rtp"]) == 1
    stream = data["rtp"][0]
    assert stream["ssrc"] == gen_sdp_pcap.SSRC
    assert stream["received"] == 99
    assert stream["lost"] == 1
    assert stream["duplicates"] == 1
    # Jitter should be calculated using 48000 Hz clock rate
    # With 20ms frames and +/-2ms jitter, jitter_ms should be around 1-2ms
    assert stream["jitter_ms"] > 0.0
    print(f"SDP Golden Test Passed: jitter_ms={stream['jitter_ms']:.3f}")
