#!/usr/bin/env bash
# Cross-check: MESMO tráfego de wire visto pelo ring live e pelo tcpdump (pcap).
# Uso: sudo bash tools/live_vs_pcap.sh [iface]
set -euo pipefail
IFACE=${1:-lo}
PCAP=/tmp/crosscheck.pcap

[ -f /tmp/traffic.pcap ] || python3 tools/gen_pcap.py /tmp/traffic.pcap
rm -f "$PCAP"

tcpdump -i "$IFACE" -w "$PCAP" 'udp port 5060 or udp port 16384' &
TCPDUMP_PID=$!
sleep 1

./build/siprtp-probe --interface "$IFACE" > /tmp/live.json 2> /tmp/live.err &
PROBE_PID=$!
sleep 1

tcpreplay -i "$IFACE" /tmp/traffic.pcap >/dev/null 2>&1
sleep 1

kill -INT "$PROBE_PID";   wait "$PROBE_PID"   || true
kill -INT "$TCPDUMP_PID"; wait "$TCPDUMP_PID" || true
sleep 1

echo "--- live  (ring):"; cat /tmp/live.json
echo "--- pcap  (tcpdump):"; ./build/siprtp-probe --pcap "$PCAP"
echo "--- ring stats:"; cat /tmp/live.err
