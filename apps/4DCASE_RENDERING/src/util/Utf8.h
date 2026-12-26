// std::string is UTF-8 everywhere in 4D CASE RENDERING; these convert to and from std::filesystem paths.
#pragma once
#include <filesystem>
#include <string>

namespace cr {
inline std::string u8str(const std::filesystem::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
inline std::filesystem::path u8path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }
}
