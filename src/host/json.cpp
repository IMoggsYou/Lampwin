// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include "host/json.h"
#include <wchar.h>
#include <wctype.h>
#include <stdlib.h>
#include <cmath>
#include <climits>
#include <unordered_set>

namespace json {

namespace {

struct Parser {
    const wchar_t* p;
    const wchar_t* end;

    void SkipWs() {
        while (p < end && (*p == L' ' || *p == L'\r' || *p == L'\n' || *p == L'\t')) ++p;
    }

    bool Literal(const wchar_t* word) {
        size_t n = wcslen(word);
        if ((size_t)(end - p) < n || wcsncmp(p, word, n) != 0) return false;
        p += n;
        return true;
    }

    bool ParseString(std::wstring* out) {
        if (p >= end || *p != L'"') return false;
        ++p;
        out->clear();
        while (p < end && *p != L'"') {
            wchar_t c = *p++;
            if (c < 0x20) return false;
            if (c != L'\\') {
                out->push_back(c);
                continue;
            }
            if (p >= end) return false;
            wchar_t e = *p++;
            switch (e) {
                case L'"': out->push_back(L'"'); break;
                case L'\\': out->push_back(L'\\'); break;
                case L'/': out->push_back(L'/'); break;
                case L'b': out->push_back(L'\b'); break;
                case L'f': out->push_back(L'\f'); break;
                case L'n': out->push_back(L'\n'); break;
                case L'r': out->push_back(L'\r'); break;
                case L't': out->push_back(L'\t'); break;
                case L'u': {
                    if (end - p < 4) return false;
                    for (int i = 0; i < 4; ++i) if (!iswxdigit(p[i])) return false;
                    wchar_t hex[5] = {p[0], p[1], p[2], p[3], 0};
                    out->push_back((wchar_t)wcstoul(hex, nullptr, 16));
                    p += 4;
                    break;
                }
                default: return false;
            }
        }
        if (p >= end) return false;
        ++p;
        for (size_t i = 0; i < out->size(); ++i) {
            wchar_t c = (*out)[i];
            if (c >= 0xD800 && c <= 0xDBFF) {
                if (++i == out->size() || (*out)[i] < 0xDC00 || (*out)[i] > 0xDFFF) return false;
            } else if (c >= 0xDC00 && c <= 0xDFFF) return false;
        }
        return true;
    }

    bool ParseValue(Value* v, int depth) {
        if (depth > 32) return false;
        SkipWs();
        if (p >= end) return false;
        wchar_t c = *p;
        if (depth == 32 && (c == L'{' || c == L'[')) return false;
        if (c == L'{') {
            ++p;
            v->type = Value::Object;
            SkipWs();
            if (p < end && *p == L'}') {
                ++p;
                return true;
            }
            std::unordered_set<std::wstring> keys;
            for (;;) {
                SkipWs();
                std::wstring key;
                if (!ParseString(&key) || !keys.insert(key).second) return false;
                SkipWs();
                if (p >= end || *p != L':') return false;
                ++p;
                Value member;
                if (!ParseValue(&member, depth + 1)) return false;
                v->members.emplace_back(std::move(key), std::move(member));
                SkipWs();
                if (p < end && *p == L',') {
                    ++p;
                    continue;
                }
                if (p < end && *p == L'}') {
                    ++p;
                    return true;
                }
                return false;
            }
        }
        if (c == L'[') {
            ++p;
            v->type = Value::Array;
            SkipWs();
            if (p < end && *p == L']') {
                ++p;
                return true;
            }
            for (;;) {
                Value item;
                if (!ParseValue(&item, depth + 1)) return false;
                v->items.push_back(std::move(item));
                SkipWs();
                if (p < end && *p == L',') {
                    ++p;
                    continue;
                }
                if (p < end && *p == L']') {
                    ++p;
                    return true;
                }
                return false;
            }
        }
        if (c == L'"') {
            v->type = Value::String;
            return ParseString(&v->str);
        }
        if (Literal(L"true")) {
            v->type = Value::Bool;
            v->boolean = true;
            return true;
        }
        if (Literal(L"false")) {
            v->type = Value::Bool;
            v->boolean = false;
            return true;
        }
        if (Literal(L"null")) {
            v->type = Value::Null;
            return true;
        }
        wchar_t* stop = nullptr;
        const wchar_t* start = p;
        auto digits = [this] {
            const wchar_t* first = p;
            while (p < end && *p >= L'0' && *p <= L'9') ++p;
            return p > first;
        };
        if (*p == L'-') ++p;
        if (p < end && *p == L'0') ++p;
        else if (!digits()) return false;
        if (p < end && *p == L'.') {
            ++p;
            if (!digits()) return false;
        }
        if (p < end && (*p == L'e' || *p == L'E')) {
            ++p;
            if (p < end && (*p == L'-' || *p == L'+')) ++p;
            if (!digits()) return false;
        }
        std::wstring num(start, p);
        v->type = Value::Number;
        v->number = wcstod(num.c_str(), &stop);
        return stop && *stop == 0 && std::isfinite(v->number);
    }
};

}  // namespace

const Value* Value::Get(const wchar_t* key) const {
    for (const auto& m : members) {
        if (m.first == key) return &m.second;
    }
    return nullptr;
}

bool Value::GetBool(const wchar_t* key, bool fallback) const {
    const Value* v = Get(key);
    return (v && v->type == Bool) ? v->boolean : fallback;
}

int Value::GetInt(const wchar_t* key, int fallback) const {
    const Value* v = Get(key);
    return (v && v->type == Number && v->number >= INT_MIN && v->number <= INT_MAX) ? (int)v->number : fallback;
}

std::vector<std::wstring> Value::GetStrings(const wchar_t* key, const std::vector<std::wstring>& fallback) const {
    const Value* v = Get(key);
    if (!v || v->type != Array) return fallback;
    std::vector<std::wstring> out;
    for (const Value& item : v->items) {
        if (item.type == String) out.push_back(item.str);
    }
    return out;
}

bool Parse(const std::wstring& text, Value* out) {
    Parser parser{text.c_str(), text.c_str() + text.size()};
    if (!parser.ParseValue(out, 0)) return false;
    parser.SkipWs();
    return parser.p == parser.end;
}

Value Bool(bool b) {
    Value v;
    v.type = Value::Bool;
    v.boolean = b;
    return v;
}

Value Number(double n) {
    Value v;
    v.type = Value::Number;
    v.number = n;
    return v;
}

Value String(const std::wstring& s) {
    Value v;
    v.type = Value::String;
    v.str = s;
    return v;
}

Value Strings(const std::vector<std::wstring>& items) {
    Value v;
    v.type = Value::Array;
    for (const std::wstring& s : items) v.items.push_back(String(s));
    return v;
}

Value Object() {
    Value v;
    v.type = Value::Object;
    return v;
}

void Set(Value* object, const wchar_t* key, Value v) {
    for (auto& m : object->members) {
        if (m.first == key) {
            m.second = std::move(v);
            return;
        }
    }
    object->members.emplace_back(key, std::move(v));
}

std::wstring Serialize(const Value& v, int indent) {
    const std::wstring pad((size_t)indent + 2, L' '), close((size_t)indent, L' ');
    switch (v.type) {
        case Value::Null: return L"null";
        case Value::Bool: return v.boolean ? L"true" : L"false";
        case Value::Number: {
            wchar_t buf[32];
            if (v.number >= -0x1p63 && v.number < 0x1p63 && std::trunc(v.number) == v.number)
                swprintf(buf, 32, L"%lld", (long long)v.number);
            else swprintf(buf, 32, L"%.17g", v.number);
            return buf;
        }
        case Value::String: return Quote(v.str);
        case Value::Array: {
            if (v.items.empty()) return L"[]";
            std::wstring out = L"[\n";
            for (size_t i = 0; i < v.items.size(); ++i) {
                out += pad + Serialize(v.items[i], indent + 2);
                out += i + 1 < v.items.size() ? L",\n" : L"\n";
            }
            return out + close + L"]";
        }
        case Value::Object: {
            if (v.members.empty()) return L"{}";
            std::wstring out = L"{\n";
            for (size_t i = 0; i < v.members.size(); ++i) {
                out += pad + Quote(v.members[i].first) + L": " + Serialize(v.members[i].second, indent + 2);
                out += i + 1 < v.members.size() ? L",\n" : L"\n";
            }
            return out + close + L"}";
        }
    }
    return L"null";
}

std::wstring Quote(const std::wstring& s) {
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        switch (c) {
            case L'"': out += L"\\\""; break;
            case L'\\': out += L"\\\\"; break;
            case L'\n': out += L"\\n"; break;
            case L'\r': out += L"\\r"; break;
            case L'\t': out += L"\\t"; break;
            default:
                if (c < 0x20) {
                    wchar_t buf[8];
                    swprintf(buf, 8, L"\\u%04x", (unsigned)c);
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    out += L"\"";
    return out;
}

}  // namespace json
