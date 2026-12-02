#include <libpq-fe.h>
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/table.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace ftxui;

struct CallRow {
    std::string call_id;
    double setup_ms{0};
    bool answered{false};
    std::string created_at;
};

struct Stats {
    int total_calls{0};
    int answered{0};
    double avg_setup{0};
    double p95_setup{0};
    int total_streams{0};
    double avg_jitter{0};
    std::string db_status{"❌ disconnected"};
};

struct PgConn {
    PGconn* raw{nullptr};
    ~PgConn() { if (raw) PQfinish(raw); }
    bool ok() const { return raw && PQstatus(raw) == CONNECTION_OK; }
};

std::unique_ptr<PgConn> connect_db(const std::string& url) {
    auto c = std::make_unique<PgConn>();
    c->raw = PQconnectdb(url.c_str());
    return c;
}

Stats fetch_stats(PGconn* conn) {
    Stats s;
    if (!conn || PQstatus(conn) != CONNECTION_OK) {
        s.db_status = "❌ disconnected";
        return s;
    }
    s.db_status = "✅ connected";
    auto exec = [&](const char* sql) -> std::string {
        PGresult* r = PQexec(conn, sql);
        if (PQresultStatus(r) != PGRES_TUPLES_OK) { PQclear(r); return "0"; }
        std::string v = PQgetvalue(r, 0, 0);
        PQclear(r);
        return v.empty() ? "0" : v;
    };
    s.total_calls = std::stoi(exec("SELECT COUNT(*) FROM calls"));
    s.answered = std::stoi(exec("SELECT COUNT(*) FROM calls WHERE answered"));
    s.avg_setup = std::stod(exec("SELECT COALESCE(AVG(setup_ms),0) FROM calls WHERE answered"));
    s.p95_setup = std::stod(exec("SELECT COALESCE(PERCENTILE_CONT(0.95) WITHIN GROUP (ORDER BY setup_ms),0) FROM calls WHERE answered"));
    s.total_streams = std::stoi(exec("SELECT COUNT(*) FROM rtp_streams"));
    s.avg_jitter = std::stod(exec("SELECT COALESCE(AVG(jitter_ms),0) FROM rtp_streams"));
    return s;
}

std::vector<CallRow> fetch_calls(PGconn* conn, int limit = 50) {
    std::vector<CallRow> out;
    if (!conn || PQstatus(conn) != CONNECTION_OK) return out;
    char sql[256];
    std::snprintf(sql, sizeof(sql),
        "SELECT call_id, setup_ms, answered, TO_CHAR(created_at, 'HH24:MI:SS') "
        "FROM calls ORDER BY created_at DESC LIMIT %d", limit);
    PGresult* r = PQexec(conn, sql);
    if (PQresultStatus(r) != PGRES_TUPLES_OK) { PQclear(r); return out; }
    for (int i = 0; i < PQntuples(r); ++i) {
        CallRow row;
        row.call_id = PQgetvalue(r, i, 0);
        std::string v = PQgetvalue(r, i, 1); row.setup_ms = v.empty() ? 0.0 : std::stod(v);
        row.answered = std::string(PQgetvalue(r, i, 2)) == "t";
        row.created_at = PQgetvalue(r, i, 3);
        out.push_back(std::move(row));
    }
    PQclear(r);
    return out;
}

int main(int argc, char** argv) {
    std::string db_url = "host=localhost port=15432 user=siprtp password=siprtp dbname=siprtp";
    if (argc > 1) db_url = argv[1];

    auto conn = connect_db(db_url);
    auto screen = ScreenInteractive::Fullscreen();

    Stats stats = fetch_stats(conn->raw);
    std::vector<CallRow> calls = fetch_calls(conn->raw);
    int selected = 0;
    std::atomic<bool> running{true};

    std::thread refresh([&] {
        while (running) {
            stats = fetch_stats(conn->raw);
            calls = fetch_calls(conn->raw);
            screen.PostEvent(Event::Custom);
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    });

    auto header = [&]() -> Element {
        return hbox({
            text(" siprtp-probe TUI v0.7.0 ") | bold | color(Color::White) | bgcolor(Color::DarkBlue),
            text(" │ ") | color(Color::DarkBlue),
            text(" DB: " + stats.db_status + " ") | (stats.db_status.find("✅") == 0 ? color(Color::Green) : color(Color::Red)),
            text(" │ Calls: " + std::to_string(stats.total_calls) + " "),
            text(" │ Answered: " + std::to_string(stats.answered) + " "),
            text(" │ P95: " + std::to_string((int)stats.p95_setup) + "ms "),
            text(" │ Streams: " + std::to_string(stats.total_streams) + " "),
        });
    };

    auto build_table = [&]() -> Element {
        std::vector<std::vector<std::string>> data;
        data.push_back({"#", "Call ID", "Setup ms", "Answered", "Time"});
        for (size_t i = 0; i < calls.size(); ++i) {
            data.push_back({
                std::to_string(i),
                calls[i].call_id,
                std::to_string((int)calls[i].setup_ms),
                calls[i].answered ? "✅" : "❌",
                calls[i].created_at,
            });
        }
        // Manual grid: separator() renders a vertical line inside hbox,
        // so we get crisp single-line column dividers (no per-cell double border).
        const int widths[5] = {4, 20, 10, 10, 10};
        auto make_row = [&](const std::vector<std::string>& cols, bool hdr) {
            Elements cells;
            for (int i = 0; i < (int)cols.size(); ++i) {
                if (i) cells.push_back(separator());
                Element e = text(cols[i]) | size(WIDTH, EQUAL, widths[i]);
                if (hdr) e = std::move(e) | bold;
                cells.push_back(std::move(e));
            }
            return hbox(std::move(cells));
        };
        Elements rows;
        rows.push_back(make_row(data[0], true));
        for (size_t r = 1; r < data.size(); ++r) {
            rows.push_back(separator());
            Element row = make_row(data[r], false);
            if ((int)r == selected) row = std::move(row) | inverted;
            rows.push_back(std::move(row));
        }
        return vbox(std::move(rows)) | border;
    };

    Element footer = text(" ↑↓ navigate │ q quit │ r refresh ") | center | dim;

    auto renderer = Renderer([&]() -> Element {
        Elements elems;
        elems.push_back(header());
        elems.push_back(separator());
        elems.push_back(text(" LIVE CALLS (last " + std::to_string(calls.size()) + ") ") | bold);
        elems.push_back(build_table());
        elems.push_back(filler());
        elems.push_back(separator());
        elems.push_back(footer);
        return vbox(std::move(elems));
    });

    auto event_handler = CatchEvent(renderer, [&](Event e) {
        if (e == Event::Character('q') || e == Event::Character('Q')) {
            running = false;
            screen.ExitLoopClosure()();
            return true;
        }
        if (e == Event::ArrowUp && selected > 0) { --selected; return true; }
        if (e == Event::ArrowDown && selected + 1 < (int)calls.size() + 1) { ++selected; return true; }
        if (e == Event::Character('r') || e == Event::Character('R')) {
            stats = fetch_stats(conn->raw);
            calls = fetch_calls(conn->raw);
            return true;
        }
        return false;
    });

    screen.Loop(event_handler);
    if (refresh.joinable()) refresh.join();
    return 0;
}
