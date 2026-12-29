#include "core/Zip.h"
#include "core/Util.h"
#include <cstring>
#include <cstdlib>

extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality);
extern "C" char* stbi_zlib_decode_noheader_malloc(const char* buffer, int len, int* outlen);

namespace c4d {

uint32_t crc32(const void* data, size_t n, uint32_t crc) {
    struct Table { uint32_t t[256]; Table() { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; } } };
    static const Table made; const uint32_t* table = made.t;      // made once, also when two threads come at the same time
    crc = ~crc;
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; i++) crc = table[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

static void put16(std::string& s, uint16_t v) { s += (char)(v & 255); s += (char)(v >> 8); }
static void put32(std::string& s, uint32_t v) { for (int i = 0; i < 4; i++) s += (char)((v >> (8 * i)) & 255); }
static uint16_t get16(const std::string& s, size_t o) { return (uint8_t)s[o] | ((uint8_t)s[o + 1] << 8); }
static uint32_t get32(const std::string& s, size_t o) { return get16(s, o) | ((uint32_t)get16(s, o + 2) << 16); }

bool zipWriteMem(std::string& out, const std::vector<ZipEntry>& entries, bool compress) {
    out.clear();
    std::string central;
    for (auto& e : entries) {
        uint32_t crc = crc32(e.data.data(), e.data.size());
        std::string payload = e.data; uint16_t method = 0;
        if (compress && e.data.size() > 64) {
            int zl = 0;
            unsigned char* z = stbi_zlib_compress((unsigned char*)e.data.data(), (int)e.data.size(), &zl, 8);
            if (z && zl > 6 && (size_t)(zl - 6) < e.data.size()) { payload.assign((char*)z + 2, zl - 6); method = 8; }
            free(z);
        }
        uint32_t off = (uint32_t)out.size();
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0x0800); put16(out, method); put16(out, 0); put16(out, 0x21);
        put32(out, crc); put32(out, (uint32_t)payload.size()); put32(out, (uint32_t)e.data.size());
        put16(out, (uint16_t)e.name.size()); put16(out, 0); out += e.name; out += payload;
        put32(central, 0x02014b50); put16(central, 20); put16(central, 20); put16(central, 0x0800); put16(central, method);
        put16(central, 0); put16(central, 0x21); put32(central, crc); put32(central, (uint32_t)payload.size());
        put32(central, (uint32_t)e.data.size()); put16(central, (uint16_t)e.name.size()); put16(central, 0); put16(central, 0);
        put16(central, 0); put16(central, 0); put32(central, 0); put32(central, off); central += e.name;
    }
    uint32_t cdOff = (uint32_t)out.size();
    out += central;
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, (uint16_t)entries.size()); put16(out, (uint16_t)entries.size());
    put32(out, (uint32_t)central.size()); put32(out, cdOff); put16(out, 0);
    return true;
}

bool zipWrite(const std::string& path, const std::vector<ZipEntry>& entries, bool compress) {
    std::string s; zipWriteMem(s, entries, compress); return writeFile(path, s);
}

bool zipReadMem(const std::string& s, std::vector<ZipEntry>& entries, std::string* err) {
    entries.clear();
    if (s.size() < 22) { if (err) *err = "not a zip"; return false; }
    size_t eocd = std::string::npos;
    for (size_t i = s.size() - 22 + 1; i-- > 0 && s.size() - i < 70000;) if (get32(s, i) == 0x06054b50) { eocd = i; break; }
    if (eocd == std::string::npos) { if (err) *err = "zip directory not found"; return false; }
    uint16_t n = get16(s, eocd + 10);
    size_t p = get32(s, eocd + 16);
    for (int k = 0; k < n; k++) {
        if (p + 46 > s.size() || get32(s, p) != 0x02014b50) { if (err) *err = "bad central directory"; return false; }
        uint16_t method = get16(s, p + 10);
        uint32_t csize = get32(s, p + 20), usize = get32(s, p + 24);
        uint16_t nl = get16(s, p + 28), xl = get16(s, p + 30), cl = get16(s, p + 32);
        uint32_t lo = get32(s, p + 42);
        ZipEntry e; e.name = s.substr(p + 46, nl);
        p += 46 + nl + xl + cl;
        if (lo + 30 > s.size()) continue;
        size_t data = lo + 30 + get16(s, lo + 26) + get16(s, lo + 28);
        if (data + csize > s.size()) continue;
        if (method == 0) e.data = s.substr(data, csize);
        else if (method == 8) {
            int ol = 0; char* o = stbi_zlib_decode_noheader_malloc(s.data() + data, (int)csize, &ol);
            if (!o) { if (err) *err = "inflate failed: " + e.name; return false; }
            e.data.assign(o, ol); free(o);
        } else { if (err) *err = "unsupported zip method"; return false; }
        (void)usize;
        if (!e.name.empty() && e.name.back() == '/') continue;
        entries.push_back(std::move(e));
    }
    return true;
}

bool zipRead(const std::string& path, std::vector<ZipEntry>& entries, std::string* err) {
    std::string s; if (!readFile(path, s)) { if (err) *err = "cannot read " + path; return false; }
    return zipReadMem(s, entries, err);
}

const ZipEntry* zipFind(const std::vector<ZipEntry>& entries, const std::string& name) {
    for (auto& e : entries) if (e.name == name) return &e;
    return nullptr;
}

static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
} // namespace c4d
