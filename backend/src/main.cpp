#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e4_http.hpp"
#include "logsearch/e4_security.hpp"
#include "logsearch/e5_recovery.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

void print_usage() {
    std::cerr
        << "Commands:\n"
        << "  produce <log> <count> <producer-id>\n"
        << "  index <log> <index>\n"
        << "  search <term> [--severity S] [--source DS] [--component C] [--from TS] [--to TS] [--mode and|or] [--limit N] [--offset N]\n"
        << "  search --tsv <log> <index> <term>\n"
        << "  recover <log> <index>\n"
        << "  serve <port> | serve <log> <index> <port>\n"
        << "  hash-password   (reads admin password from stdin; prints PBKDF2-HMAC-SHA256 hash)\n";
}

bool parse_int64_arg(const std::string& val, std::int64_t& out) {
    try {
        std::size_t idx = 0;
        long long v = std::stoll(val, &idx);
        if (idx != val.size()) return false;
        out = static_cast<std::int64_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

int handle_search_cli(int argc, char** argv) {
    ls::Query q;
    bool use_tsv = false;
    std::vector<std::string> positional;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--tsv") {
            use_tsv = true;
        } else if (arg == "--severity" && i + 1 < argc) {
            q.severity = argv[++i];
        } else if (arg == "--source" && i + 1 < argc) {
            q.source = argv[++i];
        } else if (arg == "--component" && i + 1 < argc) {
            q.component = argv[++i];
        } else if (arg == "--from" && i + 1 < argc) {
            if (!parse_int64_arg(argv[++i], q.from_ts)) {
                std::cerr << "invalid --from timestamp\n";
                return 2;
            }
        } else if (arg == "--to" && i + 1 < argc) {
            if (!parse_int64_arg(argv[++i], q.to_ts)) {
                std::cerr << "invalid --to timestamp\n";
                return 2;
            }
        } else if (arg == "--mode" && i + 1 < argc) {
            std::string m = ls::lower(argv[++i]);
            if (m == "and") q.mode = ls::MatchMode::AND;
            else if (m == "or") q.mode = ls::MatchMode::OR;
            else {
                std::cerr << "invalid --mode (expected 'and' or 'or')\n";
                return 2;
            }
        } else if (arg == "--limit" && i + 1 < argc) {
            if (!parse_int64_arg(argv[++i], q.limit)) {
                std::cerr << "invalid --limit\n";
                return 2;
            }
        } else if (arg == "--offset" && i + 1 < argc) {
            if (!parse_int64_arg(argv[++i], q.offset)) {
                std::cerr << "invalid --offset\n";
                return 2;
            }
        } else if (arg.rfind("--", 0) == 0) {
            std::cerr << "unknown or incomplete option: " << arg << '\n';
            return 2;
        } else {
            positional.push_back(arg);
        }
    }

    std::string error;
    if (use_tsv) {
        if (positional.size() < 3) {
            std::cerr << "usage: search --tsv <log> <index> <term>\n";
            return 2;
        }
        q.term = positional[2];
        auto rows = ls::search_logs_tsv(positional[0], positional[1], q, error);
        if (!error.empty()) {
            std::cerr << error << '\n';
            return 1;
        }
        for (const auto& r : rows) {
            std::cout << r.id << '\t' << r.timestamp << '\t' << r.severity << '\t'
                      << r.source << '\t' << r.message << '\n';
        }
        std::cout << "count=" << rows.size() << '\n';
        return 0;
    }

    if (!positional.empty()) {
        q.term = positional[0];
    }

    ls::QueryResult res;
    if (!ls::search_logs(q, res, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    for (const auto& r : res.records) {
        std::cout << r.record_id << '\t' << r.id << '\t' << r.timestamp << '\t'
                  << r.severity << '\t' << r.source << '\t' << r.message << '\n';
    }
    std::cout << "count=" << res.records.size()
              << " total_matches=" << res.total_matches
              << " candidates=" << res.candidate_count
              << " connect_ms=" << res.connect_ms
              << " candidate_ms=" << res.candidate_ms
              << " fetch_ms=" << res.fetch_ms
              << " latency_ms=" << res.latency_ms << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 2;
    }
    const std::string cmd = argv[1];
    const std::string log = (argc > 2 ? argv[2] : "data/logs.tsv");
    const std::string idx = (argc > 3 ? argv[3] : "data/index.tsv");
    std::string error;

    if (cmd == "produce" && argc >= 5) {
        if (!ls::generate_records(log, std::stoi(argv[3]), std::stoi(argv[4]), error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << "records generated\n";
        return 0;
    }
    if (cmd == "index") {
        if (!ls::build_index(log, idx, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << "index built\n";
        return 0;
    }
    if (cmd == "search") {
        return handle_search_cli(argc, argv);
    }
    if (cmd == "recover") {
        if (!ls::recover(log, idx, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << error << '\n';
        return 0;
    }
    if (cmd == "hash-password") {
        std::string pw;
        if (!std::getline(std::cin, pw)) {
            std::cerr << "failed to read password from stdin\n";
            return 2;
        }
        if (!pw.empty() && pw.back() == '\r') pw.pop_back();
        std::string hash;
        if (!ls::hash_password_pbkdf2(pw, hash, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << "ADMIN_PASSWORD_HASH=" << hash << '\n';
        return 0;
    }
    if (cmd == "serve") {
        std::int64_t port = 0;
        if (argc == 3) {
            if (!parse_int64_arg(argv[2], port) || port < 1 || port > 65535) {
                std::cerr << "invalid port (expected 1..65535)\n";
                return 2;
            }
            return ls::serve_http(static_cast<int>(port));
        }
        if (argc >= 5) {
            if (!parse_int64_arg(argv[4], port) || port < 1 || port > 65535) {
                std::cerr << "invalid port (expected 1..65535)\n";
                return 2;
            }
            return ls::serve_http(log, idx, static_cast<int>(port));
        }
    }
    std::cerr << "invalid command or missing arguments\n";
    return 2;
}
