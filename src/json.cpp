#include "json.h"
#include <cstdlib>
#include <cmath>

namespace pmc {

static const Json& NullJson() {
    static Json n;
    return n;
}

const Json& Json::operator[](const char* key) const {
    if (type != Obj) return NullJson();
    for (auto& p : obj) if (p.first == key) return p.second;
    return NullJson();
}

const Json& Json::operator[](size_t i) const {
    if (type != Arr || i >= arr.size()) return NullJson();
    return arr[i];
}

const Json& Json::operator[](int i) const {
    return (*this)[(size_t)i];
}

bool Json::Has(const char* key) const {
    if (type != Obj) return false;
    for (auto& p : obj) if (p.first == key) return true;
    return false;
}

std::string Json::S(const char* key, const std::string& def) const {
    const Json& j = (*this)[key];
    return j.type == Str ? j.str : def;
}

double Json::N(const char* key, double def) const {
    const Json& j = (*this)[key];
    return j.type == Num ? j.num : def;
}

bool Json::B(const char* key, bool def) const {
    const Json& j = (*this)[key];
    return j.type == Bool ? j.b : def;
}

// ---------------- 解析器 ----------------
class JsonParser {
public:
    JsonParser(const std::string& s) : s_(s) {}

    bool ParseValue(Json& out, int depth) {
        if (depth > 200) return false;
        SkipWs();
        if (i_ >= s_.size()) return false;
        char c = s_[i_];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            out.type = Json::Str;
            return ParseString(out.str);
        }
        if (c == 't') { if (s_.compare(i_, 4, "true") == 0) { i_ += 4; out.type = Json::Bool; out.b = true; return true; } return false; }
        if (c == 'f') { if (s_.compare(i_, 5, "false") == 0) { i_ += 5; out.type = Json::Bool; out.b = false; return true; } return false; }
        if (c == 'n') { if (s_.compare(i_, 4, "null") == 0) { i_ += 4; out.type = Json::Null; return true; } return false; }
        return ParseNumber(out);
    }

    bool AtEnd() { SkipWs(); return i_ >= s_.size(); }
    size_t Pos() const { return i_; }
    void SetPos(size_t p) { i_ = p; }

private:
    const std::string& s_;
    size_t i_ = 0;

    void SkipWs() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) i_++;
    }

    bool ParseObject(Json& out, int depth) {
        out.type = Json::Obj;
        i_++; // {
        SkipWs();
        if (i_ < s_.size() && s_[i_] == '}') { i_++; return true; }
        for (;;) {
            SkipWs();
            if (i_ >= s_.size() || s_[i_] != '"') return false;
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (i_ >= s_.size() || s_[i_] != ':') return false;
            i_++;
            Json v;
            if (!ParseValue(v, depth + 1)) return false;
            out.obj.emplace_back(std::move(key), std::move(v));
            SkipWs();
            if (i_ < s_.size() && s_[i_] == ',') { i_++; continue; }
            if (i_ < s_.size() && s_[i_] == '}') { i_++; return true; }
            return false;
        }
    }

    bool ParseArray(Json& out, int depth) {
        out.type = Json::Arr;
        i_++; // [
        SkipWs();
        if (i_ < s_.size() && s_[i_] == ']') { i_++; return true; }
        for (;;) {
            Json v;
            if (!ParseValue(v, depth + 1)) return false;
            out.arr.push_back(std::move(v));
            SkipWs();
            if (i_ < s_.size() && s_[i_] == ',') { i_++; continue; }
            if (i_ < s_.size() && s_[i_] == ']') { i_++; return true; }
            return false;
        }
    }

    static void AppendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out.push_back((char)cp);
        else if (cp < 0x800) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    bool ParseHex4(unsigned& cp) {
        if (i_ + 4 > s_.size()) return false;
        cp = 0;
        for (int k = 0; k < 4; k++) {
            char c = s_[i_ + k];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= (unsigned)(c - 'A' + 10);
            else return false;
        }
        i_ += 4;
        return true;
    }

    bool ParseString(std::string& out) {
        if (s_[i_] != '"') return false;
        i_++;
        out.clear();
        while (i_ < s_.size()) {
            unsigned char c = (unsigned char)s_[i_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i_ >= s_.size()) return false;
                char e = s_[i_++];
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
                        unsigned cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 1 < s_.size() && s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                            size_t save = i_;
                            i_ += 2;
                            unsigned lo = 0;
                            if (ParseHex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            else i_ = save;
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else out.push_back((char)c);
        }
        return false;
    }

    bool ParseNumber(Json& out) {
        size_t start = i_;
        if (i_ < s_.size() && (s_[i_] == '-' || s_[i_] == '+')) i_++;
        while (i_ < s_.size() && ((s_[i_] >= '0' && s_[i_] <= '9') || s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E' || s_[i_] == '-' || s_[i_] == '+')) i_++;
        if (i_ == start) return false;
        out.type = Json::Num;
        out.num = atof(s_.substr(start, i_ - start).c_str());
        return true;
    }
};

Json Json::Parse(const std::string& text, std::string* err) {
    JsonParser p(text);
    Json root;
    if (!p.ParseValue(root, 0)) {
        if (err) *err = "JSON 解析失败，位置 " + std::to_string(p.Pos());
        return Json();
    }
    return root;
}

} // namespace pmc
