#include "zip.h"
#include "util.h"
#include <cstring>
#include <vector>

namespace pmc {

namespace {

struct State {
    const uint8_t* in = nullptr;
    size_t inLen = 0;
    size_t incnt = 0;
    unsigned long long bitbuf = 0;
    int bitcnt = 0;
    bool err = false;
};

struct Huffman {
    short count[16] = {0};
    short symbol[288] = {0};
};

int Bits(State& s, int need) {
    unsigned long long val = s.bitbuf;
    while (s.bitcnt < need) {
        if (s.incnt >= s.inLen) { s.err = true; return 0; }
        val |= (unsigned long long)s.in[s.incnt++] << s.bitcnt;
        s.bitcnt += 8;
    }
    s.bitbuf = val >> need;
    s.bitcnt -= need;
    return (int)(val & ((1ull << need) - 1));
}

void BitsAlign(State& s) {
    s.bitbuf = 0;
    s.bitcnt = 0;
}

// 0 ok, <0 超额, >0 不完整
int Construct(Huffman& h, const short* length, int n) {
    int len, symbol, left;
    for (len = 0; len < 16; len++) h.count[len] = 0;
    for (symbol = 0; symbol < n; symbol++) h.count[length[symbol]]++;
    if (h.count[0] == n) return 0;
    left = 1;
    for (len = 1; len < 16; len++) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) return left;
    }
    short offs[16] = {0};
    for (len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h.count[len]);
    for (symbol = 0; symbol < n; symbol++)
        if (length[symbol] != 0) h.symbol[offs[length[symbol]]++] = (short)symbol;
    return left;
}

int Decode(State& s, const Huffman& h) {
    int len = 1, code = 0, first = 0, index = 0;
    for (;;) {
        code |= Bits(s, 1);
        if (s.err) return -1;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
        if (++len > 15) return -1;
    }
}

const short LBASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const short LEXT[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const short DBASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const short DEXT[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

void FixedTables(Huffman& lencode, Huffman& distcode) {
    short lengths[288];
    int symbol = 0;
    for (; symbol < 144; symbol++) lengths[symbol] = 8;
    for (; symbol < 256; symbol++) lengths[symbol] = 9;
    for (; symbol < 280; symbol++) lengths[symbol] = 7;
    for (; symbol < 288; symbol++) lengths[symbol] = 8;
    Construct(lencode, lengths, 288);
    for (symbol = 0; symbol < 30; symbol++) lengths[symbol] = 5;
    Construct(distcode, lengths, 30);
}

bool Codes(State& s, std::string& out, const Huffman& lencode, const Huffman& distcode) {
    for (;;) {
        int symbol = Decode(s, lencode);
        if (symbol < 0) return false;
        if (symbol < 256) {
            out.push_back((char)symbol);
        } else if (symbol == 256) {
            return true;
        } else {
            symbol -= 257;
            if (symbol >= 29) return false;
            int len = LBASE[symbol] + Bits(s, LEXT[symbol]);
            int dsym = Decode(s, distcode);
            if (dsym < 0 || dsym >= 30) return false;
            size_t dist = (size_t)(DBASE[dsym] + Bits(s, DEXT[dsym]));
            if (s.err || dist > out.size()) return false;
            size_t start = out.size() - dist;
            for (int i = 0; i < len; i++) out.push_back(out[start + i]);
        }
        if (s.err) return false;
        if (out.size() > (size_t)512 << 20) return false; // 安全上限 512MB
    }
}

bool DynamicTables(State& s, std::string&, Huffman& lencode, Huffman& distcode) {
    static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    short lengths[286 + 30];
    int nlen = Bits(s, 5) + 257;
    int ndist = Bits(s, 5) + 1;
    int ncode = Bits(s, 4) + 4;
    if (s.err || nlen > 286 || ndist > 30) return false;
    int index;
    for (index = 0; index < ncode; index++) lengths[order[index]] = (short)Bits(s, 3);
    for (; index < 19; index++) lengths[order[index]] = 0;

    Huffman lenc;
    if (Construct(lenc, lengths, 19) != 0) return false;

    index = 0;
    while (index < nlen + ndist) {
        int symbol = Decode(s, lenc);
        if (symbol < 0) return false;
        if (symbol < 16) lengths[index++] = (short)symbol;
        else {
            int len = 0;
            if (symbol == 16) {
                if (index == 0) return false;
                len = lengths[index - 1];
                symbol = 3 + Bits(s, 2);
            } else if (symbol == 17) symbol = 3 + Bits(s, 3);
            else symbol = 11 + Bits(s, 7);
            if (s.err || index + symbol > nlen + ndist) return false;
            while (symbol--) lengths[index++] = (short)len;
        }
    }
    if (lengths[256] == 0) return false;
    int err = Construct(lencode, lengths, nlen);
    if (err && (err < 0 || nlen != lencode.count[0] + lencode.count[1])) return false;
    err = Construct(distcode, lengths + nlen, ndist);
    if (err && (err < 0 || ndist != distcode.count[0] + distcode.count[1])) return false;
    return true;
}

uint32_t Read32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t Read16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

} // namespace

bool InflateRaw(const uint8_t* in, size_t inLen, std::string& out, std::string* err) {
    State s;
    s.in = in;
    s.inLen = inLen;
    out.clear();
    int last = 0;
    do {
        last = Bits(s, 1);
        int type = Bits(s, 2);
        if (s.err) { if (err) *err = "deflate 数据截断"; return false; }
        if (type == 0) {
            BitsAlign(s);
            if (s.incnt + 4 > s.inLen) { if (err) *err = "stored 块头部损坏"; return false; }
            int len = Read16(s.in + s.incnt);
            s.incnt += 4;
            if (s.incnt + len > s.inLen) { if (err) *err = "stored 块数据截断"; return false; }
            out.append((const char*)s.in + s.incnt, (size_t)len);
            s.incnt += len;
        } else if (type == 1) {
            Huffman lencode, distcode;
            FixedTables(lencode, distcode);
            if (!Codes(s, out, lencode, distcode)) { if (err) *err = "固定 Huffman 块解压失败"; return false; }
        } else if (type == 2) {
            Huffman lencode, distcode;
            if (!DynamicTables(s, out, lencode, distcode)) { if (err) *err = "动态 Huffman 表损坏"; return false; }
            if (!Codes(s, out, lencode, distcode)) { if (err) *err = "动态 Huffman 块解压失败"; return false; }
        } else {
            if (err) *err = "非法的块类型";
            return false;
        }
    } while (!last);
    return true;
}

bool ZipList(const std::wstring& zipPath, std::vector<ZipEntry>& out, std::string* err) {
    std::string buf;
    if (!ReadFileAll(zipPath, buf)) { if (err) *err = "无法读取 ZIP"; return false; }
    const uint8_t* d = (const uint8_t*)buf.data();
    size_t n = buf.size();
    if (n < 22) { if (err) *err = "ZIP 太小"; return false; }

    // 找 EOCD
    size_t eocd = std::string::npos;
    size_t start = n > 66000 ? n - 66000 : 0;
    for (size_t i = n - 22 + 1; i-- > start;) {
        if (Read32(d + i) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd == std::string::npos) { if (err) *err = "找不到 ZIP 目录"; return false; }

    uint16_t count = Read16(d + eocd + 10);
    uint32_t cdOff = Read32(d + eocd + 16);
    if (cdOff >= n) { if (err) *err = "ZIP 目录越界"; return false; }

    size_t p = cdOff;
    out.clear();
    out.reserve(count);
    for (uint16_t k = 0; k < count && p + 46 <= n; k++) {
        if (Read32(d + p) != 0x02014b50) break;
        ZipEntry e;
        e.method = Read16(d + p + 10);
        e.compSize = Read32(d + p + 20);
        e.uncompSize = Read32(d + p + 24);
        uint16_t nameLen = Read16(d + p + 28);
        uint16_t extraLen = Read16(d + p + 30);
        uint16_t cmtLen = Read16(d + p + 32);
        e.localOffset = Read32(d + p + 42);
        if (p + 46 + nameLen > n) break;
        e.name.assign((const char*)d + p + 46, nameLen);
        out.push_back(e);
        p += 46 + nameLen + extraLen + cmtLen;
    }
    return true;
}

bool ZipExtract(const std::wstring& zipPath, const std::wstring& destDir, const std::wstring& extFilter,
                const std::function<void(size_t, size_t)>& prog, std::string* err) {
    std::string buf;
    if (!ReadFileAll(zipPath, buf)) { if (err) *err = "无法读取 ZIP"; return false; }
    std::vector<ZipEntry> entries;
    if (!ZipList(zipPath, entries, err)) return false;

    const uint8_t* d = (const uint8_t*)buf.data();
    size_t n = buf.size();
    MakeDirs(destDir);

    size_t done = 0;
    for (auto& e : entries) {
        done++;
        if (prog) prog(done, entries.size());
        if (e.name.empty() || e.name.back() == '/') continue;
        if (!extFilter.empty()) {
            std::wstring wn = ToWide(e.name);
            if (!EndsWith(Lower(ToUtf8(wn)), ToUtf8(extFilter))) continue;
        }
        if (StartsWith(e.name, "META-INF/")) continue;
        if (e.localOffset + 30 > n || Read32(d + e.localOffset) != 0x04034b50) continue;

        uint16_t nameLen = Read16(d + e.localOffset + 26);
        uint16_t extraLen = Read16(d + e.localOffset + 28);
        size_t dataOff = e.localOffset + 30 + nameLen + extraLen;
        if (dataOff + e.compSize > n) continue;

        std::string data;
        if (e.method == 0) {
            data.assign((const char*)d + dataOff, (size_t)e.compSize);
        } else if (e.method == 8) {
            std::string e2;
            if (!InflateRaw(d + dataOff, (size_t)e.compSize, data, &e2)) {
                if (err) *err = "解压失败: " + e.name + " (" + e2 + ")";
                return false;
            }
        } else continue;

        std::wstring rel = ToWide(ReplaceAll(e.name, "\\", "/"));
        for (auto& ch : rel) if (ch == L'/') ch = L'\\';
        std::wstring outPath = JoinPath(destDir, rel);
        if (!WriteFileAll(outPath, data)) {
            if (err) *err = "写入失败: " + e.name;
            return false;
        }
    }
    return true;
}

} // namespace pmc
