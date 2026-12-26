// 4D CASE HUB - the tools of the suite: where each one is installed, whether it runs, its window (for the live
// 20 % view), and whether its local API answers. Finding and probing runs in a background thread (below normal priority).
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct ToolInfo {
    std::string id, title, role;
    std::string launcher;        // full path of the exe to start ("" = not found)
    std::string version;         // from the folder name, e.g. 0.6.1
    std::string zip;             // a portable zip that can be installed when no exe is found
    std::vector<std::string> procNames;   // lower-case process names of the running app
    int port = 0;                // local JSON-RPC port (0 = none yet)
    bool running = false, apiUp = false;
    uint32_t pid = 0;
    void* hwnd = nullptr;        // main window
    std::string windowTitle;
};

// a running 4D CASE app: on the screen, or at work without a window (4D CASE background mode, CFD --offscreen)
struct BackgroundApp {
    uint32_t pid = 0;
    bool window = false;         // on the screen
    void* hwnd = nullptr;        // its main window, also a hidden one
    std::string id, title, version, exe;   // id "" = an app the HUB does not know yet
    std::string project;         // folder under "projects", or the folder of the program
    std::string document;        // from the title of its hidden window
    std::string picture;         // temp\live_<pid>.jpg, "" = none
    int64_t pictureTime = 0;
    std::vector<int> ports;      // local ports it listens on
    double memGB = 0, cpuPct = 0;   // cpuPct: share of the whole PC
    int64_t started = 0;
};

struct ToolsSnapshot { std::vector<ToolInfo> tools; std::vector<BackgroundApp> apps; };

class Tools {
public:
    Tools();
    ~Tools();
    inline static bool lookOnly = false;            // off-screen pictures and tests: never start, install or bring up an app
    void start();
    void stop();
    void refreshNow();
    std::function<bool()> diskBusy;   // set before start(): true while the search for cases runs
    bool searched() const { return scannedAt_ > 0; }
    void collectOnce();   // synchronous (tests)
    std::shared_ptr<const ToolsSnapshot> snapshot();
    bool launch(const ToolInfo& t, std::string& msg);
    bool install(const ToolInfo& t, std::string& msg);   // unzip the portable zip into the folder that holds it
    void setLauncher(const std::string& id, const std::string& exe);
    // start every tool that is not running yet (4D CASE is unzipped first when only its zip is here); runs in the background
    void openAll();
    std::string lastMessage();
    static void activate(void* hwnd);
    static bool closeApp(const BackgroundApp& a, bool force, std::string& msg);   // force: end the process

private:
    void loop();
    void use(std::map<std::string, std::vector<std::string>> found, const std::vector<std::string>& zips);
    void scan();      // look for the exes (every 15 minutes)
    void probe();     // processes, windows, ports (every 2 s)
    std::vector<ToolInfo> tools_;
    std::mutex m_;
    std::condition_variable cv_;
    std::thread th_;
    std::atomic<bool> stop_{false}, kick_{false};
    std::shared_ptr<const ToolsSnapshot> snap_;
    std::atomic<int64_t> scannedAt_{0};
    struct Cpu { uint64_t busy = 0, at = 0; double pct = 0; };
    std::map<uint32_t, Cpu> cpu_;
    std::string msg_;
    std::atomic<bool> opening_{false};
    std::thread openTh_;
};
