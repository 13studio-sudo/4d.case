// 4D CASE — platform layer (Windows today; a Linux twin implements the same API).
// Borderless window with an app-drawn title bar (snap / shadow kept), GL 3.3
// core context, dialogs, clipboard, child processes with captured output.
#pragma once
#include <string>
#include <vector>
#include <functional>
#include <memory>
#include <mutex>
#include <deque>
#include <thread>
#include <atomic>
#include <cstdio>

namespace c4d {
namespace plat {

// Background mode (C4D_BACKGROUND=1 or =1700x1100, or --background): the window is never shown and never gets the focus; Claude's
// cursor and keys go straight to this program; no dialog, browser, folder or console opens; the PC's clipboard stays untouched.
bool background();
void setBackground(const std::string& size);   // before createWindow; "" = default size
void backgroundRest();                         // instead of swap: at most about 60 frames a second
void wake();                                   // any thread: ends the wait of pump
FILE* openPipe(const std::string& cmdline);    // a program without a console window that reads our output from its stdin
int closePipe(FILE* f);                        // waits for it; its exit code
bool createWindow(const char* title, int w, int h);
void destroyWindow();
void* nativeWindow();
bool pump(bool wait, int timeoutMs = 50);     // false when the app should quit
void swap();
void requestQuit();
void resetQuitFlag();
float dpiScale();
void minimize();
void toggleMaximize();
bool isMaximized();
void setFullscreen(bool on);
bool isFullscreen();
void setTitle(const std::string& t);

// app-drawn title bar: return true where a drag should move the window
void setCaptionTest(std::function<bool(int x, int y)> fn);
void setCaptionHeight(int px);

std::string exeDir();
std::string userDir();                         // %APPDATA%/13STUDIO/4DCASE
std::string documentsDir();                    // the user's Documents folder
std::string openDialog(const std::string& filter, const std::string& title);
void setModalPump(std::function<void()> fn);   // while set, file dialogs keep this thread pumping and call fn (Claude types into them)
std::string saveDialog(const std::string& filter, const std::string& defName, const std::string& title);
void setClipboard(const std::string& utf8);
std::string getClipboard();
void openUrl(const std::string& url);
void openFolder(const std::string& path);
bool openConsole(const std::string& commandLine, const std::string& cwd);   // new visible console window (e.g. PowerShell)
std::string findOnPath(const std::string& exe);
std::vector<std::string> droppedFiles();       // files dropped onto the window since last call
bool clipboardImage(std::vector<unsigned char>& rgba, int& w, int& h);   // bitmap / PNG on the clipboard (screenshot, copied picture)
std::vector<std::string> clipboardFiles();     // files copied in Explorer
void* createEvent(const std::string& name);    // named manual-reset event (signal it with setEvent)
void setEvent(void* ev);
void closeHandle(void* h);
void* startDetached(const std::string& cmdline, const std::string& cwd);   // independent process (no pipes); returns its handle
bool processRunning(void* h);

// ---- Claude drives the real cursor (AGENT > Let Claude drive): injected input, takeover watch, the orange frame
namespace input {
bool clientToScreen(float x, float y, int& sx, int& sy);
bool cursorPos(int& sx, int& sy);
void moveTo(int sx, int sy);                   // injected absolute move (screen px)
void button(int b, bool down);                 // 0 left, 1 right, 2 middle
void wheel(int clicks);                        // + away from the user (up), - towards
void key(int vk, bool down);
void unicode(unsigned ch);                     // one typed character
int vkOf(const std::string& name);             // "a", "7", "Escape", "Enter", "F6", "ctrl", "shift", "alt", "-" ... (0: unknown)
bool foreground();                             // the 4D CASE window is the active window
bool bringToFront();
bool ownsPoint(int sx, int sy);                // the 4D CASE window (not another window) is under the point
void startWatch();                             // low-level hooks: the designer's own Esc / P / mouse (not injected input)
void stopWatch();
int takeUserEvents();                          // bits: 1 Esc (stop), 2 P (pause / resume), 4 mouse shaken hard, 8 mouse button
void setTextActive(bool on);                   // a text field has the focus: P is typed, not taken
void setArmed(bool on);                        // Claude has the cursor: Esc / P / mouse are watched (and Esc / P taken)
}
// the orange frame around the window and the control bar (excluded from screen capture: never in recordings)
void driveOverlay(bool on, int state, const std::string& text);   // state 0 driving, 1 thinking, 2 paused, 3 waiting
int driveOverlayClicks();                      // bits: 1 Stop, 2 Pause / Resume (clicked on the bar)
bool driveOverlayHidden();                     // true when the system could not hide it from capture

// child process with stdout/stderr captured line by line
class Process {
public:
    ~Process();
    bool start(const std::string& cmdline, const std::string& cwd, const std::vector<std::pair<std::string, std::string>>& env = {});
    bool running();
    int exitCode() const { return code; }
    void kill();
    void closeInput();                          // end of stdin (programs that read it until EOF)
    std::vector<std::string> takeLines();
    std::string name;
private:
    void* hProc = nullptr; void* hOut = nullptr; void* hIn = nullptr; void* hJob = nullptr;   // job: kill() ends the whole process tree
    std::thread reader;
    std::mutex mx;
    std::deque<std::string> lines;
    std::atomic<bool> alive{false};
    int code = 0;
};

} // namespace plat
} // namespace c4d
