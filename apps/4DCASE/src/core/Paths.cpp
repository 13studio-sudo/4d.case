#include "core/Paths.h"
#include "core/Util.h"

namespace c4d {

static std::string s_exe, s_root, s_temp, s_err, s_vid, s_user;

void Paths::init(const std::string& exeDir, const std::string& userBase) {
    s_exe = exeDir;
    fs::path e = P(exeDir);
    // running from <repo>/bin or <repo>/build/bin: the repo root carries VERSION
    s_root = exeDir;
    for (fs::path p = e; !p.empty() && p.has_parent_path(); p = p.parent_path()) {
        if (fs::exists(p / "VERSION") && fs::exists(p / "python")) { s_root = U8(p); break; }
        if (p == p.parent_path()) break;
        if (U8(p).size() <= 3) break;
    }
    s_temp = s_root + "/temp";
    s_err = s_temp + "/error";
    s_vid = s_temp + "/video";
    s_user = userBase.empty() ? s_root + "/user" : userBase;
    std::error_code ec;
    for (auto* d : {&s_temp, &s_err, &s_vid, &s_user}) fs::create_directories(P(*d), ec);
    fs::create_directories(P(s_temp + "/loop"), ec);
    fs::create_directories(P(s_temp + "/screenshots"), ec);
}

const std::string& Paths::exeDir() { return s_exe; }
const std::string& Paths::root() { return s_root; }
const std::string& Paths::temp() { return s_temp; }
const std::string& Paths::errors() { return s_err; }
std::string Paths::videos() { return c4dfolder::place("videos", s_vid); }
const std::string& Paths::user() { return s_user; }
std::string Paths::resources() {
    if (fs::exists(P(s_exe + "/resources"))) return s_exe + "/resources";
    return s_root + "/resources";
}
std::string Paths::python() { return s_root + "/python"; }
std::string Paths::addins() { return s_root + "/addins"; }
std::string Paths::settingsFile() { return s_user + "/settings.json"; }
// bump the file name when the default dock layout changes, so old layouts are not reused
std::string Paths::layoutFile() { return s_user + "/layout2.ini"; }

} // namespace c4d
