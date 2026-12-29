// RBF0 token reader/writer adapted from src/phonelayout.h at
// https://github.com/0x000NULL/vicehook/tree/7a076f552f5404b9b7d537a7f56d54bdd58b3c99
// Private Vice Air changes: size, depth, name, token and text limits, attribute checks,
// empty-name rejection, single-document handling and comparison for round-trip tests.
/*
MIT License

Copyright (c) 2026 Ethan Aldrich

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
#include <utility>
#include <initializer_list>
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace va_rbf {

enum : uint8_t { kStruct = 0, kInt = 1, kTrue = 2, kFalse = 3, kFloat = 4, kVec3 = 5, kString = 6, kClose = 16, kData, kVersion };
struct Token { uint8_t type; std::string name, value; bool operator==(const Token&)const=default; };
using Tokens = std::vector<Token>;

inline bool read(const uint8_t* in, size_t size, Tokens& out) {
    if (!in || !out.empty() || size < 4 || size > 512u*1024 || memcmp(in, "RBF0", 4)) return false;
    size_t at = 4;
    std::vector<std::string> names;
    auto take = [&](size_t n, std::string& s) {
        if (n > size - at) return false;
        s.assign(reinterpret_cast<const char*>(in) + at, n), at += n;
        return true;
    };
    auto u16 = [&](uint32_t& v) { return size - at >= 2 && (v = in[at] | in[at + 1] << 8, at += 2, true); };
    int depth = 0;
    bool root=false;
    while (at < size) {
        if (out.size()>=30000 || (root && !depth)) return false;
        uint32_t tag, n, hi;
        Token t{};
        if (!u16(tag)) return false;
        if (tag == 0xFFFF) {
            t.type = kClose;
            if (--depth < 0) return false;
        } else if (tag == 0xFFFB) {
            if (depth || !out.empty()) return false;
            t.type = kVersion;
            if (!take(2, t.value)) return false;
        } else if (tag == 0xFFFD) {
            if (!depth) return false;
            t.type = kData;
            if (!u16(n) || !u16(hi) || !take(n | hi << 16, t.value)) return false;
        } else {
            t.type = static_cast<uint8_t>(tag >> 12);
            const uint32_t i = tag & 0xFFF;
            if ((!depth && t.type!=kStruct) || t.type > kString || i > names.size()) return false;
            if (i == names.size()) {
                std::string s;
                if (!u16(n) || !n || n>160 || !take(n, s) || s.find('\0')!=std::string::npos) return false;
                names.push_back(s);
            }
            t.name = names[i];
            size_t len = t.type == kStruct ? 6 : t.type == kInt || t.type == kFloat ? 8 : t.type == kVec3 ? 24 : 0;
            if (t.type == kString) {
                if (!u16(n)) return false;
                len = n;
            }
            if (!take(len, t.value)) return false;
            if (t.type == kStruct) {root=true; if (++depth > 96) return false;}
        }
        out.push_back(std::move(t));
    }
    return root && depth == 0 && names.size() < 4050;
}

inline std::vector<uint8_t> write(const Tokens& in) {
    std::vector<uint8_t> out{'R', 'B', 'F', '0'};
    std::map<std::string, uint32_t> names;
    auto u16 = [&](size_t v) { out.push_back(static_cast<uint8_t>(v)), out.push_back(static_cast<uint8_t>(v >> 8)); };
    auto text = [&](const std::string& s) { out.insert(out.end(), s.begin(), s.end()); };
    for (const Token& t : in) {
        if (t.type == kClose) {
            u16(0xFFFF);
        } else if (t.type == kVersion) {
            u16(0xFFFB);
        } else if (t.type == kData) {
            u16(0xFFFD), u16(t.value.size() & 0xFFFF), u16(t.value.size() >> 16);
        } else {
            const auto [it, first] = names.emplace(t.name, static_cast<uint32_t>(names.size()));
            if (it->second >= 4094) return {};
            u16(it->second | t.type << 12);
            if (first) u16(t.name.size()), text(t.name);
            if (t.type == kString) u16(t.value.size());
        }
        text(t.value);
    }
    return out;
}

// Pieces of a layout as tokens
inline Token open(const char* name, int attributes = 0) { return {kStruct, name, {0, 0, 0, 0, static_cast<char>(attributes), 0}}; }
inline Token close() { return {kClose, {}, {}}; }
inline Token type(const char* v) { return {kString, "type", v}; }
inline Token number(uint8_t kind, const char* name, int v) {
    Token t{kind, name, std::string(8, '\0')};
    const int64_t i = v;
    const double f = v;
    memcpy(&t.value[0], kind == kInt ? static_cast<const void*>(&i) : &f, 8);
    return t;
}
inline void put(Tokens& to, std::initializer_list<Token> v) { to.insert(to.end(), v); }
inline void word(Tokens& to, const char* name, const char* v) { put(to, {open(name), {kData, {}, std::string(v, strlen(v) + 1)}, close()}); }

// The token after the element (or the attribute) at AT
inline size_t past(const Tokens& t, size_t at) {
    int depth = 0;
    do depth += t[at].type == kStruct ? 1 : t[at].type == kClose ? -1 : 0;
    while (++at < t.size() && depth > 0);
    return at;
}
// The child NAME of the element at AT, or 0
inline size_t child(const Tokens& t, size_t at, const char* name) {
    const size_t end = past(t, at) - 1;
    for (size_t i = at + 1; i < end; i = past(t, i))
        if (t[i].type == kStruct && t[i].name == name) return i;
    return 0;
}

} // namespace va_rbf
