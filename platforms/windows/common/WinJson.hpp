#pragma once

#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace flowwin {

struct JsonVal {
    enum class Type { Null, Bool, Num, Str, Arr, Obj };
    Type type = Type::Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    const JsonVal* get(const std::string& k) const {
        if (type != Type::Obj) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string str(const std::string& k, const std::string& def = "") const {
        auto* v = get(k);
        return (v && v->type == Type::Str) ? v->s : def;
    }
    double num(const std::string& k, double def = 0.0) const {
        auto* v = get(k);
        return (v && v->type == Type::Num) ? v->n : def;
    }
    int integer(const std::string& k, int def = 0) const {
        double v = num(k, static_cast<double>(def));
        return static_cast<int>(std::round(std::clamp(v, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX))));
    }
    uint32_t u32(const std::string& k, uint32_t def = 0) const {
        double v = num(k, static_cast<double>(def));
        return static_cast<uint32_t>(std::round(std::clamp(v, 0.0, static_cast<double>(UINT32_MAX))));
    }
    bool boolean(const std::string& k, bool def = false) const {
        auto* v = get(k);
        return (v && v->type == Type::Bool) ? v->b : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : src_(src) {}
    bool parse(JsonVal& out) {
        skip_ws();
        if (!parse_val(out, 0)) return false;
        skip_ws();
        return pos_ == src_.size();
    }

private:
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\r' || src_[pos_] == '\n')) {
            ++pos_;
        }
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > src_.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parse_str(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char e = src_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t lo = 0;
                            if (!parse_hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                        }
                        if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
                        append_utf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else {
                if (static_cast<unsigned char>(c) < 0x20) return false;
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_val(JsonVal& out, unsigned depth) {
        if (depth >= 64) return false;
        skip_ws();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '"') {
            out.type = JsonVal::Type::Str;
            return parse_str(out.s);
        }
        if (c == '{') {
            out.type = JsonVal::Type::Obj;
            ++pos_;
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == '}') { ++pos_; return true; }
            while (pos_ < src_.size()) {
                skip_ws();
                std::string k;
                if (!parse_str(k)) return false;
                skip_ws();
                if (pos_ >= src_.size() || src_[pos_] != ':') return false;
                ++pos_;
                JsonVal v;
                if (!parse_val(v, depth + 1)) return false;
                if (!out.obj.emplace(std::move(k), std::move(v)).second) return false;
                skip_ws();
                if (pos_ < src_.size() && src_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < src_.size() && src_[pos_] == '}') { ++pos_; return true; }
                return false;
            }
            return false;
        }
        if (c == '[') {
            out.type = JsonVal::Type::Arr;
            ++pos_;
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ']') { ++pos_; return true; }
            while (pos_ < src_.size()) {
                JsonVal v;
                if (!parse_val(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                skip_ws();
                if (pos_ < src_.size() && src_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < src_.size() && src_[pos_] == ']') { ++pos_; return true; }
                return false;
            }
            return false;
        }
        if (src_.substr(pos_, 4) == "true") { out.type = JsonVal::Type::Bool; out.b = true; pos_ += 4; return true; }
        if (src_.substr(pos_, 5) == "false") { out.type = JsonVal::Type::Bool; out.b = false; pos_ += 5; return true; }
        if (src_.substr(pos_, 4) == "null") { out.type = JsonVal::Type::Null; pos_ += 4; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const size_t start = pos_;
            auto digit = [&] { return pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9'; };
            if (c == '-') ++pos_;
            if (!digit()) return false;
            if (src_[pos_] == '0') ++pos_;
            else while (digit()) ++pos_;
            if (pos_ < src_.size() && src_[pos_] == '.') {
                ++pos_;
                if (!digit()) return false;
                while (digit()) ++pos_;
            }
            if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
                ++pos_;
                if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
                if (!digit()) return false;
                while (digit()) ++pos_;
            }
            const auto end = src_.data() + pos_;
            const auto result = std::from_chars(src_.data() + start, end, out.n);
            if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(out.n)) return false;
            out.type = JsonVal::Type::Num;
            return true;
        }
        return false;
    }
};

} // namespace flowwin
