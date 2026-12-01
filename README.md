# siprtp-probe

![CI](https://github.com/triplora/siprtp-probe/actions/workflows/ci.yml/badge.svg)

C++17 SIP/RTP analyzer for Linux with Python test tooling.
Parses VoIP signaling from pcap files, measures call setup latency
(INVITE -> 200 OK), and computes per-stream RTP quality metrics
(loss, duplicates, jitter per RFC 3550 A.8). Exposes Prometheus
metrics via a non-blocking epoll HTTP endpoint.

> Built as a focused study project to deepen modern C++ and Linux
> network programming. Approximations are documented below.

## Architecture

~~~
pcap file --> Eth/IP/UDP decode --> port 5060? --> SIP parser (string_view, zero-copy)
                                        |               \-> CallTracker (setup latency)
                                        \-> RTP v2? --> RtpAnalyzer (seq/jitter/loss)
                                                          |
                              epoll metrics server <------+ (shared_mutex)
                                   :9101/metrics
~~~

## Quickstart

~~~bash
sudo apt install libpcap-dev cmake g++
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

pip install -r tools/requirements.txt
python tools/gen_pcap.py sample.pcap
./build/siprtp-probe --pcap sample.pcap            # JSON summary
./build/siprtp-probe --pcap sample.pcap --serve &  # metrics mode
curl -s localhost:9101/metrics
SIPRTP_BIN=build/siprtp-probe pytest tools/test_golden.py -q
~~~

## Design notes

- **Zero-copy SIP parsing** with `std::string_view`; views alias the packet
  buffer and are consumed immediately (no dangling).
- **RAII** for all file descriptors; sockets created with `SOCK_CLOEXEC`.
- **epoll level-triggered** + non-blocking accept loop drained to `EAGAIN`.
  LT chosen for correctness simplicity; ET + `EPOLLOUT` write state machine
  is on the roadmap.
- **`std::shared_mutex`**: packet path takes unique_lock, metrics readers
  take shared_lock. Sharding/atomics on the roadmap.
- **CI**: unit tests (Catch2), golden pcap tests (Scapy + pytest),
  ASan/UBSan job, clang-tidy (advisory).

## Known approximations (honest scope)

- RTP detection is heuristic (RTP v2 header + non-5060 port); no SDP
  negotiation yet. RTCP payload types 200-204 are skipped.
- Duplicate detection uses a 256-packet window; jitter assumes an 8 kHz
  clock (G.711). Sequence wrap handling is simplified RFC 3550 A.1.
- Offline pcap only; live capture is Phase 2.

## Roadmap

- [ ] Phase 2: live `AF_PACKET` capture + `PACKET_MMAP` ring
- [ ] Phase 2: multithreaded workers + SPSC lock-free ring
- [ ] Phase 2: SDP-aware RTP stream mapping; per-codec clock rates
- [ ] Phase 3: call detail records in PostgreSQL
- [ ] Phase 3: edge-triggered epoll + `EPOLLOUT` write state machine
- [ ] Stretch: `io_uring`, ASN.1 BER decoder, Grafana dashboard

## Benchmarks

Measured with `perf` on generated traffic - results and flamegraphs
will be published here as the project evolves.

## License

MIT

## Phase 2 (in progress)

- [x] 2.1a: AF_PACKET + PACKET_MMAP (TPACKET_V3) zero-copy ring wrapper
- [x] 2.1b: live mode via `--interface`, shared `process_packet()` decode
- [x] 2.1c: instrumented ring loop (blocks/frames/events on stderr) and
      `tools/live_vs_pcap.sh` cross-check harness (live ring vs tcpdump pcap)
- [ ] 2.2: multithreaded workers + SPSC lock-free rings
- [ ] 2.3: SDP parsing for accurate RTP stream mapping (replaces port heuristic)
- [ ] 2.4: per-codec clock rates + adaptive jitter buffer

### Open question: loopback event duplication

Live capture on `lo` reports ~2x events per wire packet (e.g. `received=99,
duplicates=101` for a 100-packet replay) while the pcap path reports 1x for
the same traffic. `tools/live_vs_pcap.sh` reproduces and isolates the delta;
root cause under investigation (candidate: loopback egress+ingress taps vs
ring frame re-read). Physical-NIC behavior expected to differ; tracked here
until measured.

### Phase 2.2: Multithreaded workers with partitioned state

- **SPSC lock-free ring** per worker (Lamport queue, `alignas(64)` cursors, `posix_memalign` 64B-aligned slots)
- **Flow-hash sticky routing**: 4-tuple (src/dst IP+port) -> worker index -> same call/stream stays on one worker
- **Partitioned state**: each worker owns its `CallTracker` + `RtpAnalyzer` -> zero `shared_mutex` in hot path
- **Graceful shutdown**: `close()` stops dispatcher, workers drain rings before exit (no packet loss)
- **Backpressure**: ring full -> explicit drop counter (counted, not silent)
- **CPU pinning**: optional `--pin` flag (Linux `pthread_setaffinity_np`)
- **TSan CI job**: clang ThreadSanitizer validates lock-free correctness
- **Benchmark**: `tools/benchmark_workers.sh <pcap>` compares 1/2/4/8 workers

**Usage:**
```bash
# Single worker (legacy, shared_mutex):
./build/siprtp-probe --pcap sample.pcap

# Multi-worker (partitioned state, no shared_mutex):
./build/siprtp-probe --pcap sample.pcap --workers 4

# Live capture with 8 workers + CPU pinning:
sudo ./build/siprtp-probe --interface eth0 --workers 8 --pin

# Benchmark:
tools/benchmark_workers.sh sample.pcap


### Phase 2.3: SDP Parsing & L3 Flow Hashing

**Architectural Insight: L3 vs L4 Hashing**
In Phase 2.2, we used L4 hashing (IP + Port) for flow distribution. However, SIP signaling (port 5060) and RTP media (dynamic ports) have different hashes, causing them to land on different workers. This broke the partitioned state model, as the `CallTracker` (SIP) and `RtpAnalyzer` (RTP) were isolated.
**Solution:** We switched the dispatcher to **L3 hashing (IP addresses only)**. This ensures that all packets belonging to the same call (signaling + media) stay on the same worker, preserving the lock-free partitioned state.

**SDP Parsing & Correlation**
- **SDP Parser**: Extracts codec, clock rate (e.g., Opus 48kHz vs G.711 8kHz), and SSRC from the SIP message body.
- **CallRegistry**: A thread-safe registry that correlates SSRC -> clock rate.
- **Per-Stream Clock Rates**: The `RtpAnalyzer` now uses the correct clock rate for each stream, ensuring accurate jitter calculation (RFC 3550).

**Usage:**
```bash
# Generate a pcap with SDP bodies
python3 tools/gen_sdp_pcap.py sdp_sample.pcap

# Run with SDP correlation
./build/siprtp-probe --pcap sdp_sample.pcap

# Run SDP golden test
SIPRTP_BIN=build/siprtp-probe pytest tools/test_sdp_golden.py -q


### Phase 2.4: Adaptive jitter buffer + per-codec clock rates

- **AdaptiveJitter**: smoothing factor adapts to jitter variance (stable
  network -> faster adaptation; unstable -> conservative). Replaces the
  fixed 1/16 of RFC 3550 A.8 with a variance-driven alpha.
- **Per-stream clock rates**: jitter is computed with each stream's real
  clock (G.711 8 kHz vs Opus 48 kHz), sourced from SDP via CallRegistry.
- **Mixed-codec validation**: `tools/test_mixed_codec_golden.py` runs two
  concurrent streams with identical physical jitter and asserts both
  report sane ms values - a wrong clock rate inflates jitter ~6x and
  fails the test.

~~~bash
python3 tools/gen_mixed_codec_pcap.py mixed_codec.pcap
./build/siprtp-probe --pcap mixed_codec.pcap
SIPRTP_BIN=build/siprtp-probe pytest tools/test_mixed_codec_golden.py -q
~~~

**Roadmap note:** a static payload-type codec table (fallback when SDP is
absent) is planned for Phase 2.5, alongside PostgreSQL CDR persistence.

### Phase 2.5: PostgreSQL CDR persistence + static codec fallback

- **Async CDR Writer**: `CdrWriter` uses an internal SPSCRing for thread-safe
  handoff from the capture path. Batch inserts via prepared statements with
  idempotent upserts (`ON CONFLICT DO UPDATE`).
- **Graceful degradation**: If PostgreSQL is unreachable, the writer logs to
  stderr and drops records (counted via `db_errors()`), never blocking the
  capture hot path.
- **Static codec table**: `codec_table.hpp` provides RFC 3551 + common dynamic
  payload type mappings as a fallback when SDP is absent.
- **Schema**: `calls` (PK: call_id) and `rtp_streams` (PK: ssrc, call_id) with
  cascading deletes and indexes on `created_at`.

~~~bash
# Start test DB
docker compose -f docker/docker-compose.test.yml up -d
PGPASSWORD=siprtp psql -h localhost -p 15432 -U siprtp -d siprtp -f sql/cdr_schema.sql

# Run with CDR enabled
./build/siprtp-probe --pcap sample.pcap \
  --cdr-db-url "host=localhost port=15432 user=siprtp password=siprtp dbname=siprtp"

# Query results
PGPASSWORD=siprtp psql -h localhost -p 15432 -U siprtp -d siprtp -c "SELECT * FROM calls;"
~~~
