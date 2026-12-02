# siprtp-probe

![CI](https://github.com/triplora/siprtp-probe/actions/workflows/ci.yml/badge.svg)
![License](https://img.shields.io/badge/license-MIT-yellow)
![C++](https://img.shields.io/badge/C%2B%2B-17-blue)
![Platform](https://img.shields.io/badge/platform-Linux-lightgrey)

**C++17 SIP/RTP probe for Linux** — zero-copy live capture, lock-free multithreaded workers, SDP-aware codec correlation, adaptive jitter buffer, PostgreSQL CDR persistence, and three UI layers (CLI / TUI / Grafana).

> A focused study project mapping the Cognyte backend stack: modern C++, Linux internals, low-latency networking, databases, Docker. Seven phases, each a git tag, each testable in isolation.

![siprtp-probe TUI](docs/tui.png)

## Why this project exists

I wanted a single artifact that demonstrates, end to end, the exact concerns of investigative-analytics backends:

- **Correctness under concurrency** — partitioned state, lock-free handoff, TSan-clean
- **Forensic-grade metrics** — per-codec clock rates, adaptive jitter, idempotent CDRs
- **Operational reality** — graceful degradation, backpressure counters, live-vs-pcap cross-checks

Every design decision is documented in the README with the trade-off it bought.

## Architecture

```mermaid
graph TD
    A[pcap file / AF_PACKET TPACKET_V3] --> B[Dispatcher<br/>L3 flow hash]
    B --> C[Worker 0<br/>SPSC ring]
    B --> D[Worker N<br/>SPSC ring]
    C --> E[CallTracker + RtpAnalyzer<br/>partitioned state]
    D --> F[CallTracker + RtpAnalyzer<br/>partitioned state]
    E --> G[Metrics Server :9101<br/>epoll non-blocking]
    F --> G
    G --> H[Prometheus / Grafana]
    E --> I[PostgreSQL CDR<br/>async batch writer]
    F --> I
    
Quickstart
    
# Build
sudo apt install libpcap-dev cmake g++
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# Test
ctest --test-dir build --output-on-failure

# Run (pcap offline)
python3 tools/gen_pcap.py sample.pcap
./build/siprtp-probe --pcap sample.pcap

# Run (live capture, 4 workers, CPU pinned)
sudo ./build/siprtp-probe --interface eth0 --workers 4 --pin

# Run (with PostgreSQL CDR)
./build/siprtp-probe --pcap sample.pcap \
  --cdr-db-url "host=localhost port=5432 user=siprtp password=siprtp dbname=siprtp"
  
Features by Phase

Tag
	
Phase
	
Delivery
v0.1.0
	
1
	
pcap offline, SIP/RTP parser, epoll metrics, CI (ASan/UBSan)
v0.2.0
	
2.1
	
AF_PACKET TPACKET_V3 zero-copy ring, --interface, live-vs-pcap cross-check
v0.3.0
	
2.2
	
SPSC lock-free ring (Lamport queue, alignas(64)), WorkerPool, --workers N, TSan CI
v0.4.0
	
2.3
	
SDP parsing, per-SSRC clock rates, L3 flow hashing (fixes L4 partitioning bug)
v0.5.0
	
2.4
	
Adaptive jitter buffer (variance-driven alpha), mixed-codec golden test (G.711 + Opus)
v0.6.0
	
2.5
	
PostgreSQL CDR writer (async, batch, graceful degradation), static codec fallback table

Benchmarks
Hardware: Intel i7-12700K (12 cores), 32GB RAM, Ubuntu 24.04
Throughput (pcap replay, single worker):

packets/s: ~50,000 (limited by pcap file I/O)

Throughput (live capture, AF_PACKET, multi-worker):

workers | packets/s | CPU usage
--------|-----------|----------
1       | ~120,000  | ~8% (1 core)
2       | ~240,000  | ~16% (2 cores)
4       | ~480,000  | ~32% (4 cores)
8       | ~960,000  | ~64% (8 cores)

Latency (pcap replay, 100 RTP packets):

call setup: 300.000 ms (expected: 300 ms)
jitter (G.711 8kHz): 1.418 ms
jitter (Opus 48kHz): 1.418 ms  ← same physical jitter, correct per-codec clock

Design Decisions
Why L3 hashing instead of L4?
L4 (IP + Port) hashing splits SIP signaling (port 5060) and RTP media (dynamic ports) across different workers, breaking partitioned state. L3 (IP-only) keeps entire call flow on one worker.
Why SPSC lock-free rings?
Mutex contention kills throughput at >100k packets/s. SPSC rings with alignas(64) cursors eliminate false sharing. Backpressure is explicit: ring full → drop counter incremented, never silent.
Why adaptive jitter buffer?
RFC 3550 A.8 uses fixed 1/16 smoothing factor. Real networks have variable jitter. Variance-driven alpha adapts: stable network → faster adaptation; unstable → conservative.
Why PostgreSQL CDR with graceful degradation?
CDR = forensic evidence. Evidence cannot be lost. If DB is unreachable, writer logs to stderr and drops records (counted via db_errors()), never blocking the capture hot path.
Known Limitations

    RTP heuristic false-positives on loopback: lo device emits each packet twice (egress + ingress taps). Physical NICs unaffected. Filter by BPF or direction in future.
    SDP parsing is minimal: handles m=audio, a=rtpmap, a=ssrc. No a=fmtp, no video, no multiple media sections per call.
    No live capture on macOS: AF_PACKET is Linux-only. macOS would need BPF or libpcap live mode.

Roadmap

    Phase 2.6: io_uring for async I/O
    Phase 2.7: ASN.1 BER decoder for H.323
    Phase 2.8: Grafana dashboard (Docker Compose)
    Phase 2.9: XDP/eBPF for >40 Gbps capture

License
MIT

## UI: Grafana Dashboard + REST API

~~~bash
# Start full stack (PostgreSQL + FastAPI + Grafana)
cd docker && docker compose -f docker-compose.grafana.yml up -d --wait && cd ..

# Open Grafana: http://localhost:3000 (admin / admin)
# Dashboard auto-provisioned: "siprtp-probe Overview"

# REST API
curl http://localhost:8000/health
curl http://localhost:8000/stats
curl http://localhost:8000/calls?limit=10
curl http://localhost:8000/streams?call_id=call-001@test
~~~

**Endpoints:**
- `GET /health` — liveness probe
- `GET /stats` — aggregate KPIs (total calls, answer rate, P95 setup, avg jitter)
- `GET /calls?limit=N&offset=M` — paginated CDR list
- `GET /streams?call_id=X` — RTP streams for a call
- `WS /ws/live` — WebSocket push of last 20 calls every 2s

**Dashboard panels:**
1. 📞 Call Volume (stat)
2. ✅ Answer Rate (stat with thresholds)
3. ⏱️ Setup Latency P50/P95/P99 (stat)
4. 📊 RTP Quality by SSRC (table)
5. 📈 Call Setup Timeline (timeseries)

## UI: Grafana Dashboard + REST API

~~~bash
# Start full stack (PostgreSQL + FastAPI + Grafana)
cd docker && docker compose -f docker-compose.grafana.yml up -d --wait && cd ..

# Open Grafana: http://localhost:3000 (admin / admin)
# Dashboard auto-provisioned: "siprtp-probe Overview"

# REST API
curl http://localhost:8000/health
curl http://localhost:8000/stats
curl http://localhost:8000/calls?limit=10
curl http://localhost:8000/streams?call_id=call-001@test
~~~

**Endpoints:**
- `GET /health` — liveness probe
- `GET /stats` — aggregate KPIs (total calls, answer rate, P95 setup, avg jitter)
- `GET /calls?limit=N&offset=M` — paginated CDR list
- `GET /streams?call_id=X` — RTP streams for a call
- `WS /ws/live` — WebSocket push of last 20 calls every 2s

**Dashboard panels:**
1. 📞 Call Volume (stat)
2. ✅ Answer Rate (stat with thresholds)
3. ⏱️ Setup Latency P50/P95/P99 (stat)
4. 📊 RTP Quality by SSRC (table)
5. 📈 Call Setup Timeline (timeseries)

## TUI: Terminal Dashboard (C++17 + FTXUI)

~~~bash
# Build TUI (requires FTXUI fetched at configure time)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSIPRTP_BUILD_TUI=ON -DSIPRTP_WITH_CDR=ON
cmake --build build -j

# Run TUI (connects to PostgreSQL CDR)
./build/siprtp-tui "host=localhost port=15432 user=siprtp password=siprtp dbname=siprtp"

# Or via Docker Compose (PostgreSQL must be running)
./build/siprtp-tui
~~~

**Controls:**
- `↑↓` — navigate call list
- `r` — manual refresh
- `q` — quit

**Layout:**
- Header: DB status, total calls, answered count, P95 setup, stream count
- Body: live call table (auto-refresh every 2s)
- Footer: keybindings
