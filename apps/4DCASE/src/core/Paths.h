// 4D CASE — well-known folders.
//   root     : repo root when running from <repo>/bin, otherwise the exe folder
//   temp     : <root>/temp            (error/, video/, loop/, screenshots/)
//   user     : %APPDATA%/13STUDIO/4DCASE  (settings.json, layout.ini)
#pragma once
#include <string>

namespace c4d {

struct Paths {
    static void init(const std::string& exeDir, const std::string& userBase);
    static const std::string& exeDir();
    static const std::string& root();
    static const std::string& temp();
    static const std::string& errors();
    static std::string videos();
    static const std::string& user();
    static std::string resources();
    static std::string python();
    static std::string addins();
    static std::string settingsFile();
    static std::string layoutFile();
};

} // namespace c4d
