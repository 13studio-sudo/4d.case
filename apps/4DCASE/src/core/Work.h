// 4D CASE - long work beside the window. The worker thread asks work::stopped() between its steps and says how far it is with
// work::step(); the window shows it (App::besideWindow, ui::busyWindow). Nothing the window draws may be touched by the worker.
#pragma once
#include <string>
#include <functional>
#include <vector>

namespace c4d {
namespace work {
struct State { std::string title, stage; float part = -1; double since = 0; bool on = false, stopping = false; };
State state();                                             // for the window
void begin(const std::string& title);
void end();
void step(const std::string& stage, float part = -1.f);    // part 0..1 of the whole job, -1 = keep the last one
void stop();                                               // the person pressed Cancel or closes the window
bool stopped();
// The list in the opening box: one line for each thing done, OK or failed. It stays after end(), so the person can read it, until the next begin().
struct Line { std::string text, note; int state = 0; double from = 0, to = 0; };      // 0 at work, 1 OK, 2 failed, 3 canceled
int open(const std::string& text);                         // a new line at work; -1 when no long work is on
void close(int line, bool ok = true, const std::string& note = "");
void add(const std::string& text, bool ok = true, const std::string& note = "");       // a finished line, also after end()
void look(const std::function<void(const std::vector<Line>&, double took, int failed)>& f);   // took < 0: still at work
void clear();
struct Item {                                              // a line for as long as a block runs; OK unless fail() was called
    int id; bool ok = true; std::string note;
    explicit Item(const std::string& text) : id(open(text)) {}
    void fail(const std::string& why) { ok = false; note = why; }
    ~Item() { close(id, ok, note); }
};
void many(size_t n, const std::function<void(size_t)>& f, const std::string& stage, float from, float to, int threads = 0);   // f(0..n-1) in several threads, stops early on stop()
}
}
