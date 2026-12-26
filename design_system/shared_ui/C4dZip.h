// C4dZip - small zip reader / writer for preset files (from 4D CASE core/Zip). Needs the stb_image and stb_image_write
// implementations in the program. In memory only.
#pragma once
#include <string>
#include <vector>
namespace c4dui {
struct ZipEntry { std::string name, data; };
bool zipWriteMem(std::string& out, const std::vector<ZipEntry>& entries, bool compress = true);
bool zipReadMem(const std::string& in, std::vector<ZipEntry>& entries, std::string* err = nullptr);
const ZipEntry* zipFind(const std::vector<ZipEntry>& entries, const std::string& name);
}
