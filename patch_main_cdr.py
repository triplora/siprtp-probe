import pathlib

p = pathlib.Path("src/main.cpp")
s = p.read_text()

# 1.1 Includes
if '#include "siprtp/cdr_writer.hpp"' not in s:
    s = s.replace('#include "siprtp/call_registry.hpp"',
                  '#include "siprtp/call_registry.hpp"\n#include "siprtp/cdr_writer.hpp"\n#include "siprtp/codec_table.hpp"')

# 1.2 CLI arg
if '--cdr-db-url' not in s:
    s = s.replace('bool pin = false;', 'bool pin = false;\n    std::string cdr_db_url;')
    s = s.replace('else if (std::strcmp(argv[i], "--pin") == 0) pin = true;',
                  'else if (std::strcmp(argv[i], "--pin") == 0) pin = true;\n        else if (std::strcmp(argv[i], "--cdr-db-url") == 0 && i + 1 < argc) cdr_db_url = argv[++i];')

# 1.3 CDR logic before return 0;
cdr_block = """
#ifdef SIPRTP_WITH_CDR
    if (!cdr_db_url.empty()) {
        std::cerr << "[main] flushing CDRs to " << cdr_db_url << "\\n";
        siprtp::CdrWriter writer(cdr_db_url);
        auto submit = [&](const std::vector<siprtp::CallRecord>& calls,
                          const std::unordered_map<uint32_t, siprtp::RtpStats>& rtp) {
            for (const auto& c : calls) {
                siprtp::CdrRecord rec;
                rec.call_id = c.call_id;
                rec.invite_ts = c.invite_ts;
                rec.answer_ts = c.answer_ts;
                rec.answered = c.answered;
                rec.setup_ms = c.setup_ms();
                for (const auto& [ssrc, st] : rtp) {
                    siprtp::CdrRecord::Stream stream;
                    stream.ssrc = ssrc;
                    stream.received = st.received;
                    stream.lost = st.lost;
                    stream.duplicates = st.duplicates;
                    stream.jitter_ms = st.jitter_ms;
                    stream.clock_hz = 8000; // Fallback; ideally from registry
                    stream.codec = siprtp::lookup_codec(0).name; // Fallback
                    rec.streams.push_back(stream);
                }
                writer.submit(std::move(rec));
            }
        };

        if (nworkers == 1) {
            // state is in scope for single-worker path
            submit(state.calls.records(), state.rtp.snapshot());
        } else {
            // pool is in scope for multi-worker path
            submit(pool.all_calls(), pool.all_rtp());
        }
        writer.close();
        std::cerr << "[main] CDR written=" << writer.written()
                  << " dropped=" << writer.dropped()
                  << " db_errors=" << writer.db_errors() << "\\n";
    }
#endif
"""

if '#ifdef SIPRTP_WITH_CDR' not in s:
    s = s.replace('    return 0;\n}', cdr_block + '    return 0;\n}')

p.write_text(s)
print("main.cpp patched successfully")
