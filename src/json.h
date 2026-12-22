// A minimal reader for catalogGet's answer: one JSON array of flat objects whose values are strings or numbers.
// Calls FN(object) for each object as a list of (key, value) pairs. Returns FALSE on malformed input.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace wu::json {

using Object = std::vector<std::pair<std::string, std::string>>;

inline void putUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
    else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
}

template <class Fn>
bool forEachObject(const std::string& s, Fn&& fn) {
    size_t i = 0;
    auto ws = [&] { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++; };
    auto hex4 = [&](unsigned& v) {
        if (i + 4 > s.size()) return false;
        v = 0;
        for (int k = 0; k < 4; k++) {
            const char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return false;
        }
        return true;
    };
    auto str = [&](std::string& out) {
        if (i >= s.size() || s[i] != '"') return false;
        i++;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) return false;
            c = s[i++];
            switch (c) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        i += 2;
                        unsigned lo;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    putUtf8(out, cp);
                    break;
                }
                default: out += c; break;
            }
        }
        if (i >= s.size()) return false;
        i++;
        return true;
    };
    auto scalar = [&](std::string& out) {
        out.clear();
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n') out += s[i++];
        return !out.empty();
    };
    ws();
    if (i >= s.size() || s[i] != '[') return false;
    i++;
    Object obj;
    std::string k, v;
    for (;;) {
        ws();
        if (i < s.size() && s[i] == ']') return true;
        if (i >= s.size() || s[i] != '{') return false;
        i++;
        obj.clear();
        for (;;) {
            ws();
            if (i < s.size() && s[i] == '}') { i++; break; }
            if (!str(k)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') return false;
            i++;
            ws();
            if (i < s.size() && s[i] == '"') { if (!str(v)) return false; }
            else if (!scalar(v)) return false;
            obj.emplace_back(k, v);
            ws();
            if (i < s.size() && s[i] == ',') { i++; continue; }
            if (i < s.size() && s[i] == '}') { i++; break; }
            return false;
        }
        fn(obj);
        ws();
        if (i < s.size() && s[i] == ',') { i++; continue; }
        if (i < s.size() && s[i] == ']') return true;
        return false;
    }
}

}  // namespace wu::json
