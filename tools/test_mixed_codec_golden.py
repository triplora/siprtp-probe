import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import gen_mixed_codec_pcap as gen

BIN = os.environ.get("SIPRTP_BIN", "build/siprtp-probe")

def test_mixed_codec_golden(tmp_path):
    pcap = tmp_path / "mixed.pcap"
    gen.build(str(pcap))
    out = subprocess.run([BIN, "--pcap", str(pcap)],
                         capture_output=True, text=True, check=True)
    data = json.loads(out.stdout)

    assert len(data["calls"]) == 1
    assert abs(data["calls"][0]["setup_ms"] - 300.0) < 5.0

    streams = {s["ssrc"]: s for s in data["rtp"]}
    assert set(streams) == {gen.SSRC_G711, gen.SSRC_OPUS}

    for ssrc in (gen.SSRC_G711, gen.SSRC_OPUS):
        s = streams[ssrc]
        assert s["received"] == 99, f"ssrc {ssrc}: received={s['received']}"
        assert s["lost"] == 1, f"ssrc {ssrc}: lost={s['lost']}"
        assert s["duplicates"] == 1, f"ssrc {ssrc}: dupes={s['duplicates']}"
        # Discriminante: mesmos +/-2ms de jitter físico em ambos os streams.
        # Se o Opus fosse suavizado com clock 8000 (errado), o jitter_ms
        # sairia ~6x maior e este assert falharia.
        assert 0.0 < s["jitter_ms"] < 5.0, \
            f"ssrc {ssrc}: jitter_ms={s['jitter_ms']} (wrong clock rate?)"

    print(f"mixed-codec OK: g711={streams[gen.SSRC_G711]['jitter_ms']:.3f}ms "
          f"opus={streams[gen.SSRC_OPUS]['jitter_ms']:.3f}ms")
