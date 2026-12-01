import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import gen_pcap

BIN = os.environ.get("SIPRTP_BIN", "build/siprtp-probe")

def test_golden(tmp_path):
    pcap = tmp_path / "golden.pcap"
    gen_pcap.build(str(pcap))
    out = subprocess.run([BIN, "--pcap", str(pcap)],
                         capture_output=True, text=True, check=True)
    data = json.loads(out.stdout)

    assert len(data["calls"]) == 1
    call = data["calls"][0]
    assert call["call_id"] == "call-001@test"
    assert abs(call["setup_ms"] - 300.0) < 5.0

    assert len(data["rtp"]) == 1
    stream = data["rtp"][0]
    assert stream["ssrc"] == gen_pcap.SSRC
    assert stream["received"] == 99
    assert stream["lost"] == 1
    assert stream["duplicates"] == 1
    assert stream["jitter_ms"] > 0.0
