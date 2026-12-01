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

