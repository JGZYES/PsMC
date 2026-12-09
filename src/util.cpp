#include "util.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace pmc {

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string ToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &r[0], n, nullptr, nullptr);
    return r;
}

std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::wstring TrimW(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string Lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = c + 32;
    return s;
}

bool StartsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool EndsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::string ReplaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::wstring ReplaceAllW(std::wstring s, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

std::wstring FormatSize(uint64_t b) {
    wchar_t buf[64];
    if (b >= 1024ull * 1024 * 1024) swprintf(buf, 64, L"%.2f GB", b / 1073741824.0);
    else if (b >= 1024ull * 1024) swprintf(buf, 64, L"%.1f MB", b / 1048576.0);
    else if (b >= 1024) swprintf(buf, 64, L"%.0f KB", b / 1024.0);
    else swprintf(buf, 64, L"%llu B", (unsigned long long)b);
    return buf;
}

std::wstring FormatCount(uint64_t n) {
    wchar_t buf[64];
    if (n >= 100000000) swprintf(buf, 64, L"%.1f亿", n / 100000000.0);
    else if (n >= 10000) swprintf(buf, 64, L"%.1f万", n / 10000.0);
    else swprintf(buf, 64, L"%llu", (unsigned long long)n);
    return buf;
}

std::wstring FormatW(const wchar_t* fmt, ...) {
    wchar_t buf[2048];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    return buf;
}

// ---------------- MD5 ----------------
namespace {
inline uint32_t Rotl(uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }
struct Md5Ctx { uint32_t a = 0x67452301u, b = 0xefcdab89u, c = 0x98badcfeu, d = 0x10325476u; uint64_t len = 0; uint8_t buf[64]; size_t bl = 0; };

void Md5Block(Md5Ctx& s, const uint8_t* p) {
    static const uint32_t K[64] = {
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static const int R[64] = {
        7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
        5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
        4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
        6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    uint32_t m[16];
    memcpy(m, p, 64);
    uint32_t A = s.a, B = s.b, Cc = s.c, D = s.d;
    for (int i = 0; i < 64; i++) {
        uint32_t f; int g;
        if (i < 16)      { f = (B & Cc) | (~B & D);      g = i; }
        else if (i < 32) { f = (D & B) | (~D & Cc);      g = (5 * i + 1) % 16; }
        else if (i < 48) { f = B ^ Cc ^ D;               g = (3 * i + 5) % 16; }
        else             { f = Cc ^ (B | ~D);            g = (7 * i) % 16; }
        uint32_t tmp = D; D = Cc; Cc = B;
        B = B + Rotl(A + f + K[i] + m[g], R[i]);
        A = tmp;
    }
    s.a += A; s.b += B; s.c += Cc; s.d += D;
}

void Md5Update(Md5Ctx& s, const uint8_t* p, size_t n) {
    s.len += n;
    while (n) {
        size_t take = std::min(n, 64 - s.bl);
        memcpy(s.buf + s.bl, p, take);
        s.bl += take; p += take; n -= take;
        if (s.bl == 64) { Md5Block(s, s.buf); s.bl = 0; }
    }
}

std::string Md5Final(Md5Ctx& s) {
    uint64_t bits = s.len * 8;
    uint8_t pad = 0x80;
    Md5Update(s, &pad, 1);
    uint8_t zero = 0;
    while (s.bl != 56) Md5Update(s, &zero, 1);
    uint8_t lenb[8];
    for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (8 * i));
    Md5Update(s, lenb, 8);
    uint8_t dig[16];
    uint32_t v[4] = {s.a, s.b, s.c, s.d};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) dig[i * 4 + j] = (uint8_t)(v[i] >> (8 * j));
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < 16; i++) { out.push_back(hex[dig[i] >> 4]); out.push_back(hex[dig[i] & 15]); }
    return out;
}
} // namespace

std::string Md5Hex(const std::string& data) {
    Md5Ctx s;
    Md5Update(s, (const uint8_t*)data.data(), data.size());
    return Md5Final(s);
}

std::string UrlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') out.push_back((char)c);
        else if (c == ' ') out.push_back('+');
        else { out.push_back('%'); out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
    }
    return out;
}

std::string RandomHex(size_t bytes) {
    std::string out;
    static const char* hex = "0123456789abcdef";
    for (size_t i = 0; i < bytes; i++) {
        unsigned v = (unsigned)(rand() & 0xFF) ^ (unsigned)(GetTickCount64() >> (i % 8));
        out.push_back(hex[v >> 4]);
        out.push_back(hex[v & 15]);
    }
    return out;
}

// ---------------- 路径 / 文件 ----------------
std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring p(buf);
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    wchar_t last = a.back();
    if (last == L'\\' || last == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring FileNameOf(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::wstring DirNameOf(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"" : path.substr(0, pos);
}

bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

uint64_t FileSize(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    return ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}

bool MakeDirs(const std::wstring& p) {
    if (p.empty()) return false;
    if (DirExists(p)) return true;
    std::wstring cur;
    size_t i = 0;
    if (p.size() > 1 && p[1] == L':') { cur = p.substr(0, 2); i = 2; }
    while (i <= p.size()) {
        if (i == p.size() || p[i] == L'\\' || p[i] == L'/') {
            if (cur.size() > 2 || (cur.size() == 2 && cur[1] != L':')) {
                if (!cur.empty() && !DirExists(cur)) CreateDirectoryW(cur.c_str(), nullptr);
            }
            if (i < p.size()) cur.push_back(p[i]);
        } else cur.push_back(p[i]);
        i++;
    }
    return DirExists(p);
}

bool ReadFileAll(const std::wstring& p, std::string& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz)) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    size_t off = 0;
    while (off < out.size()) {
        DWORD rd = 0;
        DWORD want = (DWORD)std::min<size_t>(out.size() - off, 1 << 20);
        if (!ReadFile(h, &out[off], want, &rd, nullptr) || rd == 0) break;
        off += rd;
    }
    CloseHandle(h);
    out.resize(off);
    return true;
}

bool WriteFileAll(const std::wstring& p, const std::string& data) {
    MakeDirs(DirNameOf(p));
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = true;
    if (!data.empty()) ok = WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) != 0;
    CloseHandle(h);
    return ok && wr == data.size();
}

bool RemoveFile2(const std::wstring& p) {
    return DeleteFileW(p.c_str()) != 0;
}

std::vector<std::wstring> ListDirs(const std::wstring& p) {
    std::vector<std::wstring> out;
    std::wstring pat = JoinPath(p, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L".."))
            out.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

// ---------------- Config ----------------
bool Config::Load(const std::wstring& path) {
    std::string data;
    if (!ReadFileAll(path, data)) return false;
    kv_.clear();
    for (auto& line : Split(data, '\n')) {
        std::string l = Trim(line);
        if (l.empty() || l[0] == '#') continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        kv_.push_back({Trim(l.substr(0, eq)), ToWide(Trim(l.substr(eq + 1)))});
    }
    return true;
}

bool Config::Save(const std::wstring& path) const {
    std::string out;
    for (auto& p : kv_) out += p.first + "=" + ToUtf8(p.second) + "\n";
    return WriteFileAll(path, out);
}

std::wstring Config::Get(const std::string& k, const std::wstring& def) const {
    for (auto& p : kv_) if (p.first == k) return p.second;
    return def;
}

void Config::Set(const std::string& k, const std::wstring& v) {
    for (auto& p : kv_) if (p.first == k) { p.second = v; return; }
    kv_.push_back({k, v});
}

// ---------------- Log ----------------
void Log::Add(const std::wstring& line) {
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t ts[32];
    swprintf(ts, 32, L"%02d:%02d:%02d ", st.wHour, st.wMinute, st.wSecond);
    std::lock_guard<std::mutex> lk(m_);
    lines_.push_back(std::wstring(ts) + line);
    while (lines_.size() > 400) lines_.pop_front();
}

void Log::Clear() { std::lock_guard<std::mutex> lk(m_); lines_.clear(); }

std::vector<std::wstring> Log::Snapshot(size_t maxLines) {
    std::lock_guard<std::mutex> lk(m_);
    size_t n = std::min(maxLines, lines_.size());
    return std::vector<std::wstring>(lines_.end() - n, lines_.end());
}

// ---------------- Job ----------------
void Job::Start(const std::wstring& s) {
    std::lock_guard<std::mutex> lk(m);
    status = s; detail.clear(); progress = 0.f;
    running = true; finished = false; failed = false; error.clear();
    cancel = false;
}

void Job::Update(const std::wstring& s, float p) {
    std::lock_guard<std::mutex> lk(m);
    status = s; progress = p;
}

void Job::SetDetail(const std::wstring& d) {
    std::lock_guard<std::mutex> lk(m);
    detail = d;
}

void Job::Done() {
    std::lock_guard<std::mutex> lk(m);
    running = false; finished = true; failed = false; progress = 1.f;
}

void Job::Fail(const std::wstring& e) {
    std::lock_guard<std::mutex> lk(m);
    running = false; finished = true; failed = true; error = e;
}

bool Job::IsRunning() {
    std::lock_guard<std::mutex> lk(m);
    return running;
}

void Job::Read(std::wstring& st, std::wstring& de, float& p, bool& run, bool& fail, std::wstring& err) {
    std::lock_guard<std::mutex> lk(m);
    st = status; de = detail; p = progress; run = running; fail = failed; err = error;
}

} // namespace pmc
