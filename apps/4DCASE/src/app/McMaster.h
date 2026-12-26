// 4D CASE — McMaster-Carr parts: a browser window on mcmaster.com whose downloads
// land in the 4D CASE library and are inserted into the open design.
#pragma once
#include <string>
#include <vector>

namespace c4d {
class App;

namespace mcm {

std::string libraryDir();            // Documents\4D CASE\library
std::string partsDir();              // ...\library\McMaster-Carr (downloaded parts are kept here)
std::string incomingDir();           // ...\library\_incoming (the browser's download folder)
bool open(App& app);                 // pop out the McMaster-Carr window (Edge / Chrome app window, own profile)
void poll(App& app);                 // every frame: finished downloads -> library -> design
bool watching();

struct Item { std::string path, name, folder, ext; unsigned long long bytes = 0; };
const std::vector<Item>& items(bool refresh = false);   // library files (cached, refreshed every 2 s)
bool insertable(const std::string& ext);

} // namespace mcm
} // namespace c4d
