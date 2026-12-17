#include "logsearch/e4_security.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <unordered_map>
#include <vector>

namespace ls {

namespace {

constexpr int kMinPbkdf2Iterations = 10000;
constexpr int kMaxPbkdf2Iterations = 5000000;
constexpr int kSaltBytes = 16;
constexpr int kDerivedKeyBytes = 32;
constexpr std::size_t kSessionTokenBytes = 32;
constexpr std::size_t kMaxActiveSessions = 16;
constexpr std::size_t kMaxRateBuckets = 4096;

// Fixed dummy hash used when username does not match to equalize PBKDF2 timing.
const char* const kDummyPbkdf2Hash =
    "pbkdf2_sha256$210000$00112233445566778899aabbccddeeff$"
    "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";

std::string trim_copy(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string strip_quotes(std::string s) {
    if (s.size() >= 2) {
        if ((s.front() == '"' && s.back() == '"') ||
            (s.front() == '\'' && s.back() == '\'')) {
            return s.substr(1, s.size() - 2);
        }
    }
    return s;
}

void load_dotenv_into_map(std::unordered_map<std::string, std::string>& kv) {
    const std::vector<std::string> candidate_paths = {
        ".env",
        "../.env",
        "../../.env"
    };
    for (const auto& path : candidate_paths) {
        std::ifstream in(path);
        if (!in) continue;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string trimmed = trim_copy(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            if (trimmed.rfind("export ", 0) == 0) {
                trimmed = trim_copy(trimmed.substr(7));
            }
            const auto eq = trimmed.find('=');
            if (eq == std::string::npos || eq == 0) continue;
            std::string key = trim_copy(trimmed.substr(0, eq));
            std::string val = strip_quotes(trim_copy(trimmed.substr(eq + 1)));
            if (kv.find(key) == kv.end()) {
                kv.emplace(std::move(key), std::move(val));
            }
        }
        break;
    }
}

std::string resolve_setting(const char* name,
                            const std::unordered_map<std::string, std::string>& dotenv,
                            const std::string& fallback = "") {
    if (const char* env_val = std::getenv(name)) {
        std::string s = trim_copy(env_val);
        if (!s.empty()) return s;
    }
    auto it = dotenv.find(name);
    if (it != dotenv.end() && !it->second.empty()) {
        return it->second;
    }
    return fallback;
}

std::string bytes_to_hex(const unsigned char* data, std::size_t len) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0F]);
        out.push_back(kHex[data[i] & 0x0F]);
    }
    return out;
}

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool hex_to_bytes(const std::string& hex, std::vector<unsigned char>& out) {
    if (hex.empty() || (hex.size() % 2) != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int hi = hex_nibble(hex[i]);
        const int lo = hex_nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<unsigned char>((hi << 4) | lo));
    }
    return true;
}

bool parse_pbkdf2_hash_string(const std::string& stored,
                              int& out_iterations,
                              std::vector<unsigned char>& out_salt,
                              std::vector<unsigned char>& out_dk) {
    const std::string prefix = "pbkdf2_sha256$";
    if (stored.rfind(prefix, 0) != 0) return false;
    const auto p1 = prefix.size();
    const auto p2 = stored.find('$', p1);
    if (p2 == std::string::npos) return false;
    const auto p3 = stored.find('$', p2 + 1);
    if (p3 == std::string::npos) return false;
    if (stored.find('$', p3 + 1) != std::string::npos) return false;

    const std::string iter_str = stored.substr(p1, p2 - p1);
    const std::string salt_hex = stored.substr(p2 + 1, p3 - (p2 + 1));
    const std::string dk_hex = stored.substr(p3 + 1);

    if (iter_str.empty()) return false;
    for (unsigned char c : iter_str) {
        if (!std::isdigit(c)) return false;
    }
    try {
        long long iters = std::stoll(iter_str);
        if (iters < kMinPbkdf2Iterations || iters > kMaxPbkdf2Iterations) return false;
        out_iterations = static_cast<int>(iters);
    } catch (...) {
        return false;
    }

    if (!hex_to_bytes(salt_hex, out_salt) || out_salt.size() != kSaltBytes) return false;
    if (!hex_to_bytes(dk_hex, out_dk) || out_dk.size() != kDerivedKeyBytes) return false;
    return true;
}

bool is_valid_admin_username(const std::string& u) {
    if (u.empty() || u.size() > 64) return false;
    for (unsigned char c : u) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    return true;
}

bool parse_bool_setting(const std::string& raw, bool& out) {
    std::string v = trim_copy(raw);
    for (char& ch : v) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (v == "true" || v == "1" || v == "yes") {
        out = true;
        return true;
    }
    if (v == "false" || v == "0" || v == "no") {
        out = false;
        return true;
    }
    return false;
}

std::string sha256_hex(const std::string& input) {
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(input.data()), input.size(), digest);
    std::string hex = bytes_to_hex(digest, SHA256_DIGEST_LENGTH);
    OPENSSL_cleanse(digest, sizeof(digest));
    return hex;
}

bool is_word_char(unsigned char c) {
    return std::isalnum(c) || c == '_' || c == '-';
}

bool is_token_char(unsigned char c) {
    return std::isalnum(c) || c == '.' || c == '_' || c == '~' ||
           c == '+' || c == '/' || c == '-' || c == '=';
}

bool is_email_local_char(unsigned char c) {
    return std::isalnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-';
}

bool is_email_domain_char(unsigned char c) {
    return std::isalnum(c) || c == '.' || c == '-';
}

bool iequals_at(const std::string& s, std::size_t pos, const char* lit, std::size_t lit_len) {
    if (pos + lit_len > s.size()) return false;
    for (std::size_t i = 0; i < lit_len; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[pos + i])) !=
            static_cast<unsigned char>(lit[i])) {
            return false;
        }
    }
    return true;
}

bool luhn_valid(const std::string& digits) {
    if (digits.size() < 13 || digits.size() > 19) return false;
    int sum = 0;
    bool dbl = false;
    for (std::size_t idx = digits.size(); idx-- > 0;) {
        int d = digits[idx] - '0';
        if (dbl) {
            d *= 2;
            if (d > 9) d -= 9;
        }
        sum += d;
        dbl = !dbl;
    }
    return (sum % 10) == 0;
}

std::string redact_pem_blocks(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    std::size_t pos = 0;
    while (pos < in.size()) {
        const auto begin_pos = in.find("-----BEGIN ", pos);
        if (begin_pos == std::string::npos) {
            out.append(in, pos, in.size() - pos);
            break;
        }
        const auto header_end = in.find("PRIVATE KEY-----", begin_pos);
        if (header_end == std::string::npos) {
            out.append(in, pos, in.size() - pos);
            break;
        }
        out.append(in, pos, begin_pos - pos);
        const auto end_pos = in.find("-----END ", header_end);
        if (end_pos != std::string::npos) {
            const auto tail_end = in.find("-----", end_pos + 9);
            if (tail_end != std::string::npos) {
                out.append("[REDACTED_PRIVATE_KEY]");
                pos = tail_end + 5;
                continue;
            }
        }
        out.append("[REDACTED_PRIVATE_KEY]");
        break;
    }
    return out;
}

std::string redact_url_credentials(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;
    while (i < in.size()) {
        const auto scheme_sep = in.find("://", i);
        if (scheme_sep == std::string::npos) {
            out.append(in, i, in.size() - i);
            break;
        }
        const std::size_t auth_start = scheme_sep + 3;
        out.append(in, i, auth_start - i);
        // Scan authority up to whitespace, /, ?, #, ", ', or end
        std::size_t end_auth = auth_start;
        while (end_auth < in.size()) {
            const unsigned char c = static_cast<unsigned char>(in[end_auth]);
            if (std::isspace(c) || c == '/' || c == '?' || c == '#' ||
                c == '"' || c == '\'' || c == '>' || c == ',') {
                break;
            }
            ++end_auth;
        }
        const std::string authority = in.substr(auth_start, end_auth - auth_start);
        const auto at_pos = authority.rfind('@');
        if (at_pos != std::string::npos) {
            const auto colon_pos = authority.find(':');
            if (colon_pos != std::string::npos && colon_pos < at_pos) {
                out.append(authority, 0, colon_pos + 1);
                out.append("[REDACTED]");
                out.append(authority, at_pos, authority.size() - at_pos);
                i = end_auth;
                continue;
            }
        }
        out.append(authority);
        i = end_auth;
    }
    return out;
}

bool is_key_ident_char(unsigned char c) {
    return std::isalnum(c) || c == '_' || c == '-';
}

bool is_sensitive_key_name(const std::string& raw_key) {
    if (raw_key.empty() || raw_key.size() > 64) return false;
    std::string norm;
    norm.reserve(raw_key.size());
    for (unsigned char c : raw_key) {
        if (c == '-') norm.push_back('_');
        else norm.push_back(static_cast<char>(std::tolower(c)));
    }

    static const char* const kSensitiveNames[] = {
        "client_secret", "api_secret", "jwt_secret", "signing_secret",
        "private_key", "secret_key", "access_key", "encryption_key",
        "master_key", "signing_key", "api_key", "apikey",
        "auth_token", "access_token", "refresh_token", "id_token",
        "session_token", "csrf_token", "bearer_token", "oauth_token",
        "db_password", "pgpassword", "password", "passwd", "pwd",
        "secret", "credentials", "credential", "session_id", "sessionid",
        "authorization", "x_api_key", "x_auth_token", "set_cookie", "cookie",
        "social_security", "ssn", "token", "pass", "phone", "mobile", "tel"
    };

    for (const char* s : kSensitiveNames) {
        std::size_t slen = 0;
        while (s[slen] != '\0') ++slen;
        if (norm.size() == slen && norm.compare(0, slen, s) == 0) {
            return true;
        }
        if (norm.size() > slen + 1 &&
            norm[norm.size() - slen - 1] == '_' &&
            norm.compare(norm.size() - slen, slen, s) == 0) {
            return true;
        }
    }
    return false;
}

std::string normalize_origin_value(const std::string& raw) {
    std::string s = trim_copy(raw);
    while (!s.empty() && s.back() == '/') {
        s.pop_back();
    }
    if (s.empty() || s.size() > 256 || s == "*") return "";
    for (unsigned char c : s) {
        if (c <= 0x20 || c >= 0x7F) return "";
    }
    std::size_t scheme_len = 0;
    std::string lower_prefix;
    for (std::size_t i = 0; i < std::min<std::size_t>(s.size(), 8); ++i) {
        lower_prefix.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
    }
    if (lower_prefix.rfind("http://", 0) == 0) {
        scheme_len = 7;
    } else if (lower_prefix.rfind("https://", 0) == 0) {
        scheme_len = 8;
    } else {
        return "";
    }
    const std::string hostport = s.substr(scheme_len);
    if (hostport.empty()) return "";
    if (hostport.find('/') != std::string::npos ||
        hostport.find('?') != std::string::npos ||
        hostport.find('#') != std::string::npos ||
        hostport.find('@') != std::string::npos) {
        return "";
    }
    std::string out = lower_prefix.substr(0, scheme_len);
    for (std::size_t i = scheme_len; i < s.size(); ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
    }
    return out;
}

std::vector<std::string> default_trusted_origins() {
    return {
        "http://localhost:3000",
        "http://127.0.0.1:3000",
        "http://localhost:4173",
        "http://127.0.0.1:4173",
        "http://localhost:5173",
        "http://127.0.0.1:5173"
    };
}

std::vector<std::string> load_trusted_origins_from_env() {
    std::unordered_map<std::string, std::string> dotenv;
    load_dotenv_into_map(dotenv);

    std::string raw = resolve_setting("CORS_ALLOWED_ORIGINS", dotenv);
    if (raw.empty()) {
        raw = resolve_setting("CORS_ALLOWED_ORIGIN", dotenv);
    }
    if (raw.empty()) {
        return default_trusted_origins();
    }

    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= raw.size()) {
        const auto comma = raw.find(',', pos);
        const std::string item = (comma == std::string::npos)
            ? raw.substr(pos)
            : raw.substr(pos, comma - pos);
        const std::string norm = normalize_origin_value(item);
        if (!norm.empty() && std::find(out.begin(), out.end(), norm) == out.end()) {
            out.push_back(norm);
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

std::string redact_kv_secrets(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;

    while (i < in.size()) {
        // 1. XML credential elements: <tag ...>value</tag>
        if (in[i] == '<' && i + 2 < in.size() && in[i + 1] != '/') {
            std::size_t tstart = i + 1;
            std::size_t tend = tstart;
            while (tend < in.size() && (tend - tstart) < 64) {
                const unsigned char tc = static_cast<unsigned char>(in[tend]);
                if (!std::isalnum(tc) && tc != '_' && tc != '-' && tc != ':') break;
                ++tend;
            }
            if (tend > tstart && tend < in.size()) {
                const std::string full_tag = in.substr(tstart, tend - tstart);
                const auto colon_pos = full_tag.rfind(':');
                const std::string local_tag = (colon_pos == std::string::npos)
                    ? full_tag
                    : full_tag.substr(colon_pos + 1);
                if (is_sensitive_key_name(local_tag)) {
                    std::size_t gt = tend;
                    bool self_closing = false;
                    bool bad_open = false;
                    while (gt < in.size() && (gt - i) < 256) {
                        if (in[gt] == '<') {
                            bad_open = true;
                            break;
                        }
                        if (in[gt] == '>') {
                            if (gt > tend && in[gt - 1] == '/') self_closing = true;
                            break;
                        }
                        ++gt;
                    }
                    if (!bad_open && !self_closing && gt < in.size() && in[gt] == '>') {
                        const std::size_t val_start = gt + 1;
                        std::size_t close_lt = in.find("</", val_start);
                        if (close_lt != std::string::npos) {
                            const std::size_t close_name_start = close_lt + 2;
                            if (close_name_start + full_tag.size() < in.size() &&
                                iequals_at(in, close_name_start, full_tag.c_str(), full_tag.size()) &&
                                in[close_name_start + full_tag.size()] == '>') {
                                bool has_nested_lt = false;
                                bool has_non_ws = false;
                                for (std::size_t k = val_start; k < close_lt; ++k) {
                                    if (in[k] == '<') {
                                        has_nested_lt = true;
                                        break;
                                    }
                                    if (!std::isspace(static_cast<unsigned char>(in[k]))) {
                                        has_non_ws = true;
                                    }
                                }
                                if (!has_nested_lt && has_non_ws) {
                                    out.append(in, i, val_start - i);
                                    out.append("[REDACTED]");
                                    out.append(in, close_lt, (close_name_start + full_tag.size() + 1) - close_lt);
                                    i = close_name_start + full_tag.size() + 1;
                                    continue;
                                }
                            }
                        }
                    }
                }
            }
        }

        // 2. Compound & standard key=value / key:value / key%3Dvalue / "key":"value" / 'key':'value'
        const bool at_key_start =
            (i == 0) || !is_key_ident_char(static_cast<unsigned char>(in[i - 1]));

        if (at_key_start && is_key_ident_char(static_cast<unsigned char>(in[i]))) {
            std::size_t kend = i;
            while (kend < in.size() && (kend - i) < 64 &&
                   is_key_ident_char(static_cast<unsigned char>(in[kend]))) {
                ++kend;
            }
            const std::string full_key = in.substr(i, kend - i);
            if (is_sensitive_key_name(full_key)) {
                std::size_t j = kend;
                if (i > 0 && (in[i - 1] == '"' || in[i - 1] == '\'') &&
                    j < in.size() && in[j] == in[i - 1]) {
                    ++j;
                }
                while (j < in.size() && (in[j] == ' ' || in[j] == '\t')) ++j;

                std::size_t sep_len = 0;
                bool pct_sep = false;
                if (j < in.size() && (in[j] == '=' || in[j] == ':')) {
                    sep_len = 1;
                } else if (j + 3 <= in.size() &&
                           (iequals_at(in, j, "%3d", 3) || iequals_at(in, j, "%3a", 3))) {
                    sep_len = 3;
                    pct_sep = true;
                }

                if (sep_len > 0) {
                    std::size_t sep_end = j + sep_len;
                    while (sep_end < in.size() && (in[sep_end] == ' ' || in[sep_end] == '\t')) {
                        ++sep_end;
                    }
                    if (sep_end < in.size() && in[sep_end] != '\r' && in[sep_end] != '\n') {
                        out.append(in, i, sep_end - i);

                        if (!pct_sep && (in[sep_end] == '"' || in[sep_end] == '\'')) {
                            const char quote = in[sep_end];
                            out.push_back(quote);
                            std::size_t v = sep_end + 1;
                            while (v < in.size()) {
                                if (in[v] == '\\' && v + 1 < in.size()) {
                                    v += 2;
                                    continue;
                                }
                                if (in[v] == quote) {
                                    ++v;
                                    break;
                                }
                                ++v;
                            }
                            out.append("[REDACTED]");
                            out.push_back(quote);
                            i = v;
                            continue;
                        }

                        if (!pct_sep && iequals_at(in, sep_end, "bearer ", 7)) {
                            out.append(in, sep_end, 7);
                            sep_end += 7;
                            while (sep_end < in.size() && in[sep_end] == ' ') {
                                out.push_back(' ');
                                ++sep_end;
                            }
                        } else if (!pct_sep && iequals_at(in, sep_end, "basic ", 6)) {
                            out.append(in, sep_end, 6);
                            sep_end += 6;
                            while (sep_end < in.size() && in[sep_end] == ' ') {
                                out.push_back(' ');
                                ++sep_end;
                            }
                        }

                        std::size_t v = sep_end;
                        while (v < in.size()) {
                            const unsigned char vc = static_cast<unsigned char>(in[v]);
                            if (std::isspace(vc) || vc == ',' || vc == ';' ||
                                vc == '&' || vc == '}' || vc == ']' ||
                                vc == '"' || vc == '\'' || vc == '<') {
                                break;
                            }
                            if (pct_sep && v + 3 <= in.size() && iequals_at(in, v, "%26", 3)) {
                                break;
                            }
                            ++v;
                        }
                        if (v > sep_end) {
                            out.append("[REDACTED]");
                            i = v;
                            continue;
                        }
                    }
                }
            }
        }

        out.push_back(in[i]);
        ++i;
    }
    return out;
}

std::string redact_tokens_and_pii(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;

    while (i < in.size()) {
        const bool at_boundary =
            (i == 0) || !is_word_char(static_cast<unsigned char>(in[i - 1]));

        // 1. Bearer / Basic inline auth tokens
        if (at_boundary && (iequals_at(in, i, "bearer ", 7) || iequals_at(in, i, "basic ", 6))) {
            const std::size_t scheme_len = iequals_at(in, i, "bearer ", 7) ? 7 : 6;
            std::size_t vstart = i + scheme_len;
            while (vstart < in.size() && in[vstart] == ' ') ++vstart;
            std::size_t vend = vstart;
            while (vend < in.size() && is_token_char(static_cast<unsigned char>(in[vend]))) {
                ++vend;
            }
            if (vend - vstart >= 6) {
                out.append(in, i, vstart - i);
                out.append("[REDACTED]");
                i = vend;
                continue;
            }
        }

        const bool at_token_boundary =
            (i == 0) || !std::isalnum(static_cast<unsigned char>(in[i - 1]));

        // 2. JWT tokens (eyJ... . eyJ... . ...)
        if (at_token_boundary && in.compare(i, 3, "eyJ") == 0) {
            std::size_t v = i;
            int dots = 0;
            while (v < in.size()) {
                const unsigned char c = static_cast<unsigned char>(in[v]);
                if (std::isalnum(c) || c == '_' || c == '-') {
                    ++v;
                } else if (c == '.') {
                    ++dots;
                    ++v;
                } else {
                    break;
                }
            }
            if (dots == 2 && (v - i) >= 24) {
                out.append("[REDACTED_JWT]");
                i = v;
                continue;
            }
        }

        // 3. Known API key / token prefixes
        if (at_token_boundary) {
            static const char* const kPrefixes[] = {
                "github_pat_", "ghp_", "gho_", "ghu_", "ghs_", "glpat-",
                "sk_live_", "sk_test_", "pk_live_", "sb_secret_", "AIza", "AKIA",
                "xoxb-", "xoxp-", "xoxa-", "xoxr-", "xoxs-"
            };
            bool hit_prefix = false;
            for (const char* pfx : kPrefixes) {
                std::size_t plen = 0;
                while (pfx[plen] != '\0') ++plen;
                if (in.compare(i, plen, pfx) == 0) {
                    std::size_t v = i + plen;
                    while (v < in.size()) {
                        const unsigned char c = static_cast<unsigned char>(in[v]);
                        if (!std::isalnum(c) && c != '_' && c != '-') break;
                        ++v;
                    }
                    if (v - i >= 16) {
                        out.append("[REDACTED_SECRET]");
                        i = v;
                        hit_prefix = true;
                        break;
                    }
                }
            }
            if (hit_prefix) continue;
        }

        // 4. Email addresses
        if ((i == 0 || !is_email_local_char(static_cast<unsigned char>(in[i - 1]))) &&
            std::isalnum(static_cast<unsigned char>(in[i]))) {
            std::size_t scan = i;
            while (scan < in.size() && is_email_local_char(static_cast<unsigned char>(in[scan]))) {
                ++scan;
            }
            if (scan > i && scan < in.size() && in[scan] == '@') {
                std::size_t dom = scan + 1;
                std::size_t dot_count = 0;
                std::size_t last_dot = std::string::npos;
                while (dom < in.size() && is_email_domain_char(static_cast<unsigned char>(in[dom]))) {
                    if (in[dom] == '.') {
                        ++dot_count;
                        last_dot = dom;
                    }
                    ++dom;
                }
                if (dot_count >= 1 && last_dot > scan + 1 && (dom - last_dot - 1) >= 2 &&
                    in[dom - 1] != '.' && in[dom - 1] != '-') {
                    out.append("[REDACTED_EMAIL]");
                    i = dom;
                    continue;
                }
            }
        }

        // 5. US SSN (DDD-DD-DDDD)
        if ((i == 0 || !std::isdigit(static_cast<unsigned char>(in[i - 1]))) &&
            i + 11 <= in.size() &&
            std::isdigit(static_cast<unsigned char>(in[i])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 1])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 2])) &&
            in[i + 3] == '-' &&
            std::isdigit(static_cast<unsigned char>(in[i + 4])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 5])) &&
            in[i + 6] == '-' &&
            std::isdigit(static_cast<unsigned char>(in[i + 7])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 8])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 9])) &&
            std::isdigit(static_cast<unsigned char>(in[i + 10])) &&
            (i + 11 == in.size() || !std::isdigit(static_cast<unsigned char>(in[i + 11])))) {
            out.append("[REDACTED_SSN]");
            i += 11;
            continue;
        }

        // 6. Phone numbers (+1-555-234-5678, (555) 234-5678, 555-234-5678)
        if ((i == 0 || !std::isdigit(static_cast<unsigned char>(in[i - 1]))) &&
            (in[i] == '+' || in[i] == '(' || std::isdigit(static_cast<unsigned char>(in[i])))) {
            // Pattern A: +CC[- ]?(NNN)[- ]?NNN[- ]?NNNN or +XXXXXXXXXXX (10-15 digits with +)
            if (in[i] == '+' && i + 1 < in.size() &&
                (std::isdigit(static_cast<unsigned char>(in[i + 1])) || in[i + 1] == ' ')) {
                std::size_t p = i + 1;
                std::string digits;
                bool ok = true;
                while (p < in.size()) {
                    const unsigned char c = static_cast<unsigned char>(in[p]);
                    if (std::isdigit(c)) {
                        digits.push_back(static_cast<char>(c));
                        ++p;
                    } else if (c == '-' || c == ' ' || c == '(' || c == ')') {
                        if (digits.size() >= 10) break;
                        ++p;
                    } else {
                        break;
                    }
                }
                if (ok && digits.size() >= 10 && digits.size() <= 15 &&
                    (p == in.size() || !std::isdigit(static_cast<unsigned char>(in[p])))) {
                    out.append("[REDACTED_PHONE]");
                    i = p;
                    continue;
                }
            }
            // Pattern B: (NNN) NNN-NNNN or NNN-NNN-NNNN
            if (in[i] == '(' && i + 14 <= in.size() &&
                std::isdigit(static_cast<unsigned char>(in[i + 1])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 2])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 3])) &&
                in[i + 4] == ')' && (in[i + 5] == ' ' || in[i + 5] == '-') &&
                std::isdigit(static_cast<unsigned char>(in[i + 6])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 7])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 8])) &&
                in[i + 9] == '-' &&
                std::isdigit(static_cast<unsigned char>(in[i + 10])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 11])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 12])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 13])) &&
                (i + 14 == in.size() || !std::isdigit(static_cast<unsigned char>(in[i + 14])))) {
                out.append("[REDACTED_PHONE]");
                i += 14;
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(in[i])) && i + 12 <= in.size() &&
                std::isdigit(static_cast<unsigned char>(in[i + 1])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 2])) &&
                in[i + 3] == '-' &&
                std::isdigit(static_cast<unsigned char>(in[i + 4])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 5])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 6])) &&
                in[i + 7] == '-' &&
                std::isdigit(static_cast<unsigned char>(in[i + 8])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 9])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 10])) &&
                std::isdigit(static_cast<unsigned char>(in[i + 11])) &&
                (i + 12 == in.size() || !std::isdigit(static_cast<unsigned char>(in[i + 12])))) {
                out.append("[REDACTED_PHONE]");
                i += 12;
                continue;
            }
        }

        // 7. Credit card numbers (13-19 digits, optionally grouped by '-' or ' ', Luhn-checked)
        if ((i == 0 || !std::isdigit(static_cast<unsigned char>(in[i - 1]))) &&
            std::isdigit(static_cast<unsigned char>(in[i]))) {
            std::size_t p = i;
            std::string digits;
            std::size_t seps = 0;
            bool last_sep = false;
            while (p < in.size() && digits.size() < 20) {
                const unsigned char c = static_cast<unsigned char>(in[p]);
                if (std::isdigit(c)) {
                    digits.push_back(static_cast<char>(c));
                    last_sep = false;
                    ++p;
                } else if ((c == '-' || c == ' ') && !last_sep && !digits.empty() && digits.size() < 16) {
                    ++seps;
                    last_sep = true;
                    ++p;
                } else {
                    break;
                }
            }
            if (!last_sep && (digits.size() >= 15 || (digits.size() >= 13 && seps >= 2)) &&
                digits.size() <= 19 &&
                (p == in.size() || !std::isdigit(static_cast<unsigned char>(in[p]))) &&
                luhn_valid(digits)) {
                out.append("[REDACTED_CARD]");
                i = p;
                continue;
            }
        }

        out.push_back(in[i]);
        ++i;
    }
    return out;
}

} // namespace

bool constant_time_equals(const std::string& a, const std::string& b) {
    const std::size_t max_len = std::max(a.size(), b.size());
    if (max_len == 0) return true;
    volatile unsigned char diff = (a.size() == b.size()) ? 0 : 1;
    for (std::size_t i = 0; i < max_len; ++i) {
        const unsigned char ca = (i < a.size()) ? static_cast<unsigned char>(a[i]) : 0;
        const unsigned char cb = (i < b.size()) ? static_cast<unsigned char>(b[i]) : 0;
        diff = static_cast<unsigned char>(diff | (ca ^ cb));
    }
    return diff == 0;
}

bool hash_password_pbkdf2(const std::string& password,
                          std::string& out_hash,
                          std::string& error,
                          int iterations) {
    out_hash.clear();
    error.clear();
    if (password.empty()) {
        error = "password must not be empty";
        return false;
    }
    if (iterations < kMinPbkdf2Iterations || iterations > kMaxPbkdf2Iterations) {
        error = "PBKDF2 iteration count out of allowed range";
        return false;
    }

    unsigned char salt[kSaltBytes];
    if (RAND_bytes(salt, kSaltBytes) != 1) {
        error = "failed to generate cryptographic salt";
        return false;
    }

    unsigned char dk[kDerivedKeyBytes];
    const int rc = PKCS5_PBKDF2_HMAC(
        password.data(),
        static_cast<int>(password.size()),
        salt,
        kSaltBytes,
        iterations,
        EVP_sha256(),
        kDerivedKeyBytes,
        dk
    );
    if (rc != 1) {
        OPENSSL_cleanse(salt, sizeof(salt));
        OPENSSL_cleanse(dk, sizeof(dk));
        error = "PBKDF2-HMAC-SHA256 derivation failed";
        return false;
    }

    out_hash = "pbkdf2_sha256$" + std::to_string(iterations) + "$" +
               bytes_to_hex(salt, kSaltBytes) + "$" +
               bytes_to_hex(dk, kDerivedKeyBytes);
    OPENSSL_cleanse(salt, sizeof(salt));
    OPENSSL_cleanse(dk, sizeof(dk));
    return true;
}

bool verify_password_pbkdf2(const std::string& password, const std::string& stored_hash) {
    if (password.empty()) return false;
    int iterations = 0;
    std::vector<unsigned char> salt;
    std::vector<unsigned char> expected_dk;
    if (!parse_pbkdf2_hash_string(stored_hash, iterations, salt, expected_dk)) {
        return false;
    }

    unsigned char actual_dk[kDerivedKeyBytes];
    const int rc = PKCS5_PBKDF2_HMAC(
        password.data(),
        static_cast<int>(password.size()),
        salt.data(),
        static_cast<int>(salt.size()),
        iterations,
        EVP_sha256(),
        kDerivedKeyBytes,
        actual_dk
    );
    const bool match = (rc == 1) && (CRYPTO_memcmp(expected_dk.data(), actual_dk, kDerivedKeyBytes) == 0);
    OPENSSL_cleanse(actual_dk, sizeof(actual_dk));
    if (!expected_dk.empty()) OPENSSL_cleanse(expected_dk.data(), expected_dk.size());
    if (!salt.empty()) OPENSSL_cleanse(salt.data(), salt.size());
    return match;
}

bool load_admin_auth_config(AdminAuthConfig& out) {
    out = AdminAuthConfig{};
    std::unordered_map<std::string, std::string> dotenv;
    load_dotenv_into_map(dotenv);

    const std::string username = resolve_setting("ADMIN_USERNAME", dotenv);
    const std::string password_hash = resolve_setting("ADMIN_PASSWORD_HASH", dotenv);
    const std::string ttl_str = resolve_setting("ADMIN_SESSION_TTL_SECONDS", dotenv, "3600");
    const std::string secure_cookie_str = resolve_setting("ADMIN_COOKIE_SECURE", dotenv, "false");
    const std::string json_token_str = resolve_setting("ADMIN_ALLOW_JSON_TOKEN", dotenv, "false");

    if (username.empty() || password_hash.empty()) {
        out.config_error = "administrator authentication is not configured (set ADMIN_USERNAME and ADMIN_PASSWORD_HASH)";
        return false;
    }
    if (!is_valid_admin_username(username)) {
        out.config_error = "invalid ADMIN_USERNAME configuration";
        return false;
    }

    int dummy_iters = 0;
    std::vector<unsigned char> dummy_salt;
    std::vector<unsigned char> dummy_dk;
    if (!parse_pbkdf2_hash_string(password_hash, dummy_iters, dummy_salt, dummy_dk)) {
        out.config_error = "invalid ADMIN_PASSWORD_HASH format";
        return false;
    }
    if (!dummy_salt.empty()) OPENSSL_cleanse(dummy_salt.data(), dummy_salt.size());
    if (!dummy_dk.empty()) OPENSSL_cleanse(dummy_dk.data(), dummy_dk.size());

    int ttl = 3600;
    for (unsigned char c : ttl_str) {
        if (!std::isdigit(c)) {
            out.config_error = "invalid ADMIN_SESSION_TTL_SECONDS configuration";
            return false;
        }
    }
    try {
        long long parsed_ttl = std::stoll(ttl_str);
        if (parsed_ttl < 60 || parsed_ttl > 86400) {
            out.config_error = "ADMIN_SESSION_TTL_SECONDS must be between 60 and 86400";
            return false;
        }
        ttl = static_cast<int>(parsed_ttl);
    } catch (...) {
        out.config_error = "invalid ADMIN_SESSION_TTL_SECONDS configuration";
        return false;
    }

    bool secure_cookies = false;
    if (!parse_bool_setting(secure_cookie_str, secure_cookies)) {
        out.config_error = "invalid ADMIN_COOKIE_SECURE configuration (expected true/false)";
        return false;
    }
    bool allow_json_token = false;
    if (!parse_bool_setting(json_token_str, allow_json_token)) {
        out.config_error = "invalid ADMIN_ALLOW_JSON_TOKEN configuration (expected true/false)";
        return false;
    }

    out.configured = true;
    out.username = username;
    out.password_hash = password_hash;
    out.session_ttl_seconds = ttl;
    out.secure_cookies = secure_cookies;
    out.allow_json_token = allow_json_token;
    out.config_error.clear();
    return true;
}

std::string redact_sensitive_text(const std::string& input) {
    if (input.empty()) return input;
    std::string step1 = redact_pem_blocks(input);
    std::string step2 = redact_url_credentials(step1);
    std::string step3 = redact_kv_secrets(step2);
    return redact_tokens_and_pii(step3);
}

RateLimiter::RateLimiter(int max_requests, int window_seconds)
    : max_requests_(std::max(1, max_requests)),
      window_seconds_(std::max(1, window_seconds)) {}

void RateLimiter::configure(int max_requests, int window_seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    max_requests_ = std::max(1, max_requests);
    window_seconds_ = std::max(1, window_seconds);
    buckets_.clear();
}

bool RateLimiter::allow(const std::string& key, int& retry_after_seconds) {
    retry_after_seconds = 0;
    const std::string bucket_key = key.empty() ? "unknown" : key;
    const auto now = std::chrono::steady_clock::now();

    std::lock_guard<std::mutex> lock(mutex_);
    const auto window = std::chrono::seconds(window_seconds_);

    if (buckets_.size() >= kMaxRateBuckets) {
        for (auto it = buckets_.begin(); it != buckets_.end();) {
            if (now - it->second.window_start >= window) {
                it = buckets_.erase(it);
            } else {
                ++it;
            }
        }
        if (buckets_.size() >= kMaxRateBuckets) {
            buckets_.clear();
        }
    }

    auto& bucket = buckets_[bucket_key];
    if (bucket.count == 0 || (now - bucket.window_start) >= window) {
        bucket.window_start = now;
        bucket.count = 1;
        return true;
    }

    if (bucket.count < max_requests_) {
        ++bucket.count;
        return true;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - bucket.window_start);
    const int rem = window_seconds_ - static_cast<int>(elapsed.count());
    retry_after_seconds = std::max(1, rem);
    return false;
}

void RateLimiter::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    buckets_.clear();
}

int RateLimiter::max_requests() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return max_requests_;
}

int RateLimiter::window_seconds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return window_seconds_;
}

SecurityManager::SecurityManager()
    : public_limiter_(60, 60),
      login_limiter_(10, 60),
      admin_limiter_(120, 60) {}

void SecurityManager::set_admin_config(const AdminAuthConfig& cfg) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    has_override_config_ = true;
    override_config_ = cfg;
}

void SecurityManager::clear_admin_config_override() {
    std::lock_guard<std::mutex> lock(config_mutex_);
    has_override_config_ = false;
    override_config_ = AdminAuthConfig{};
}

AdminAuthConfig SecurityManager::current_admin_config() const {
    {
        std::lock_guard<std::mutex> lock(config_mutex_);
        if (has_override_config_) {
            return override_config_;
        }
    }
    AdminAuthConfig cfg;
    load_admin_auth_config(cfg);
    return cfg;
}

void SecurityManager::set_public_rate_limit(int max_requests, int window_seconds) {
    public_limiter_.configure(max_requests, window_seconds);
}

void SecurityManager::set_login_rate_limit(int max_requests, int window_seconds) {
    login_limiter_.configure(max_requests, window_seconds);
}

void SecurityManager::set_admin_rate_limit(int max_requests, int window_seconds) {
    admin_limiter_.configure(max_requests, window_seconds);
}

void SecurityManager::reset_rate_limits() {
    public_limiter_.clear();
    login_limiter_.clear();
    admin_limiter_.clear();
}

void SecurityManager::set_local_data_dir(const std::string& dir) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    local_data_dir_ = dir.empty() ? "data" : dir;
    const std::filesystem::path base(local_data_dir_);
    local_log_path_ = (base / "logs.tsv").string();
    local_index_path_ = (base / "index.tsv").string();
}

std::string SecurityManager::local_data_dir() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return local_data_dir_;
}

void SecurityManager::set_local_log_and_index_paths(const std::string& log_path, const std::string& index_path) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    local_log_path_ = log_path.empty() ? "data/logs.tsv" : log_path;
    local_index_path_ = index_path.empty() ? "data/index.tsv" : index_path;
    const std::filesystem::path parent = std::filesystem::path(local_log_path_).parent_path();
    local_data_dir_ = parent.empty() ? "." : parent.string();
}

std::string SecurityManager::local_log_path() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return local_log_path_;
}

std::string SecurityManager::local_index_path() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return local_index_path_;
}

void SecurityManager::set_producer_tsv_mode(bool enabled) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    producer_tsv_mode_ = enabled;
}

bool SecurityManager::producer_tsv_mode() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return producer_tsv_mode_;
}

void SecurityManager::set_allowed_origins(const std::vector<std::string>& origins) {
    std::vector<std::string> normalized;
    for (const auto& o : origins) {
        const std::string n = normalize_origin_value(o);
        if (!n.empty() && std::find(normalized.begin(), normalized.end(), n) == normalized.end()) {
            normalized.push_back(n);
        }
    }
    std::lock_guard<std::mutex> lock(config_mutex_);
    has_override_origins_ = true;
    override_origins_ = std::move(normalized);
}

void SecurityManager::clear_allowed_origins_override() {
    std::lock_guard<std::mutex> lock(config_mutex_);
    has_override_origins_ = false;
    override_origins_.clear();
}

std::vector<std::string> SecurityManager::allowed_origins() const {
    {
        std::lock_guard<std::mutex> lock(config_mutex_);
        if (has_override_origins_) {
            return override_origins_;
        }
    }
    return load_trusted_origins_from_env();
}

bool SecurityManager::is_trusted_origin(const std::string& origin) const {
    const std::string norm = normalize_origin_value(origin);
    if (norm.empty()) return false;
    const std::vector<std::string> list = allowed_origins();
    return std::find(list.begin(), list.end(), norm) != list.end();
}

bool SecurityManager::secure_cookies_enabled() const {
    return current_admin_config().secure_cookies;
}

bool SecurityManager::allow_json_token_enabled() const {
    return current_admin_config().allow_json_token;
}

bool SecurityManager::check_public_rate_limit(const std::string& client_ip, int& retry_after_seconds) {
    return public_limiter_.allow("pub:" + client_ip, retry_after_seconds);
}

bool SecurityManager::check_login_rate_limit(const std::string& client_ip, int& retry_after_seconds) {
    return login_limiter_.allow("login:" + client_ip, retry_after_seconds);
}

bool SecurityManager::check_admin_rate_limit(const std::string& client_ip, int& retry_after_seconds) {
    return admin_limiter_.allow("adm:" + client_ip, retry_after_seconds);
}

void SecurityManager::prune_expired_sessions_locked(std::chrono::steady_clock::time_point now) {
    for (auto it = sessions_.begin(); it != sessions_.end();) {
        if (now >= it->second.expires_at) {
            it = sessions_.erase(it);
        } else {
            ++it;
        }
    }
}

LoginResult SecurityManager::login(const std::string& username,
                                   const std::string& password,
                                   std::string& out_token,
                                   std::string& out_csrf_token,
                                   int& out_ttl_seconds,
                                   std::string& out_error) {
    out_token.clear();
    out_csrf_token.clear();
    out_ttl_seconds = 0;
    out_error.clear();

    const AdminAuthConfig cfg = current_admin_config();
    if (!cfg.configured) {
        out_error = cfg.config_error.empty()
            ? "administrator authentication is not configured"
            : cfg.config_error;
        return LoginResult::NotConfigured;
    }

    const bool user_ok = constant_time_equals(username, cfg.username);
    // Always verify against a hash so wrong-username attempts perform the same PBKDF2 work.
    const bool pass_ok = verify_password_pbkdf2(password, user_ok ? cfg.password_hash : kDummyPbkdf2Hash);
    if (!user_ok || !pass_ok) {
        out_error = "invalid administrator credentials";
        return LoginResult::InvalidCredentials;
    }

    unsigned char raw[kSessionTokenBytes];
    unsigned char raw_csrf[kSessionTokenBytes];
    if (RAND_bytes(raw, static_cast<int>(kSessionTokenBytes)) != 1 ||
        RAND_bytes(raw_csrf, static_cast<int>(kSessionTokenBytes)) != 1) {
        OPENSSL_cleanse(raw, sizeof(raw));
        OPENSSL_cleanse(raw_csrf, sizeof(raw_csrf));
        out_error = "failed to generate session token";
        return LoginResult::NotConfigured;
    }
    const std::string token = bytes_to_hex(raw, kSessionTokenBytes);
    const std::string csrf_token = bytes_to_hex(raw_csrf, kSessionTokenBytes);
    OPENSSL_cleanse(raw, sizeof(raw));
    OPENSSL_cleanse(raw_csrf, sizeof(raw_csrf));

    const std::string token_digest = sha256_hex(token);
    const auto now = std::chrono::steady_clock::now();
    const auto expires_at = now + std::chrono::seconds(cfg.session_ttl_seconds);

    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        prune_expired_sessions_locked(now);
        while (sessions_.size() >= kMaxActiveSessions) {
            auto oldest = sessions_.begin();
            for (auto it = sessions_.begin(); it != sessions_.end(); ++it) {
                if (it->second.created_at < oldest->second.created_at) {
                    oldest = it;
                }
            }
            sessions_.erase(oldest);
        }
        sessions_[token_digest] = SessionEntry{cfg.username, csrf_token, now, expires_at};
    }

    out_token = token;
    out_csrf_token = csrf_token;
    out_ttl_seconds = cfg.session_ttl_seconds;
    return LoginResult::Success;
}

LoginResult SecurityManager::login(const std::string& username,
                                   const std::string& password,
                                   std::string& out_token,
                                   int& out_ttl_seconds,
                                   std::string& out_error) {
    std::string unused_csrf;
    return login(username, password, out_token, unused_csrf, out_ttl_seconds, out_error);
}

void SecurityManager::logout(const std::string& token) {
    if (token.empty()) return;
    const std::string token_digest = sha256_hex(token);
    std::lock_guard<std::mutex> lock(session_mutex_);
    sessions_.erase(token_digest);
}

SessionInfo SecurityManager::validate_session(const std::string& token) {
    SessionInfo info;
    if (token.size() != kSessionTokenBytes * 2) return info;
    for (unsigned char c : token) {
        if (!std::isxdigit(c)) return info;
    }

    const AdminAuthConfig cfg = current_admin_config();
    if (!cfg.configured) return info;

    const std::string token_digest = sha256_hex(token);
    const auto now = std::chrono::steady_clock::now();

    std::lock_guard<std::mutex> lock(session_mutex_);
    prune_expired_sessions_locked(now);
    auto it = sessions_.find(token_digest);
    if (it == sessions_.end()) return info;
    if (!constant_time_equals(it->second.username, cfg.username)) {
        sessions_.erase(it);
        return info;
    }
    const auto rem = std::chrono::duration_cast<std::chrono::seconds>(it->second.expires_at - now);
    if (rem.count() <= 0) {
        sessions_.erase(it);
        return info;
    }

    info.valid = true;
    info.username = it->second.username;
    info.csrf_token = it->second.csrf_token;
    info.expires_in_seconds = rem.count();
    return info;
}

void SecurityManager::clear_sessions() {
    std::lock_guard<std::mutex> lock(session_mutex_);
    sessions_.clear();
}

SecurityManager& default_security_manager() {
    static SecurityManager instance;
    return instance;
}

} // namespace ls
