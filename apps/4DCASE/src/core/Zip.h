// 4D CASE — minimal ZIP reader/writer (store + deflate) used for presets and
// the native .case document container. Deflate comes from stb (already vendored).
#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <cstddef>

namespace c4d {

struct ZipEntry { std::string name; std::string data; };

bool zipWriteMem(std::string& out, const std::vector<ZipEntry>& entries, bool compress = true);
bool zipWrite(const std::string& path, const std::vector<ZipEntry>& entries, bool compress = true);
bool zipReadMem(const std::string& in, std::vector<ZipEntry>& entries, std::string* err = nullptr);
bool zipRead(const std::string& path, std::vector<ZipEntry>& entries, std::string* err = nullptr);
const ZipEntry* zipFind(const std::vector<ZipEntry>& entries, const std::string& name);

uint32_t crc32(const void* data, size_t n, uint32_t crc = 0);

} // namespace c4d
