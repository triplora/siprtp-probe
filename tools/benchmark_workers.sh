#!/usr/bin/env bash
set -euo pipefail
PCAP=${1:-sample.pcap}
[ -f "$PCAP" ] || { echo "usage: $0 <pcap>"; exit 1; }
echo "workers,packets,setup_ms,jitter_ms"
for n in 1 2 4 8; do
    out=$(./build/siprtp-probe --pcap "$PCAP" --workers "$n" 2>/dev/null)
    packets=$(echo "$out" | python3 -c "import sys,json; d=json.load(sys.stdin); print(sum(s['received'] for s in d['rtp']))")
    setup=$(echo "$out" | python3 -c "import sys,json; d=json.load(sys.stdin); print(d['calls'][0]['setup_ms'] if d['calls'] else 0)")
    jitter=$(echo "$out" | python3 -c "import sys,json; d=json.load(sys.stdin); print(d['rtp'][0]['jitter_ms'] if d['rtp'] else 0)")
    echo "$n,$packets,$setup,$jitter"
done
