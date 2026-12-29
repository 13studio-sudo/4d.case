#include "core/Work.h"
#include "core/Util.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace c4d {
namespace work {
static std::mutex mx; static State st; static std::atomic<bool> halt{false};
static std::vector<Line> lines; static double tookSec = -1; static int nFailed = 0;
State state() { std::lock_guard<std::mutex> lk(mx); State s = st; s.stopping = halt; return s; }
void begin(const std::string& title) { std::lock_guard<std::mutex> lk(mx); st = State(); st.title = title; st.since = nowSec(); st.on = true; halt = false; lines.clear(); tookSec = -1; nFailed = 0; }
void end() {
    std::lock_guard<std::mutex> lk(mx); const double t = nowSec(); tookSec = st.on ? t - st.since : 0;
    for (auto& l : lines) if (!l.state) { l.state = halt ? 3 : 2; l.to = t; if (l.state == 2) nFailed++; }      // what was still at work did not finish
    st = State(); halt = false;
}
int open(const std::string& text) { std::lock_guard<std::mutex> lk(mx); if (!st.on) return -1; Line l; l.text = text; l.from = nowSec(); lines.push_back(l); return (int)lines.size() - 1; }
void close(int i, bool ok, const std::string& note) {
    std::lock_guard<std::mutex> lk(mx); if (i < 0 || i >= (int)lines.size() || lines[i].state) return;
    lines[i].state = halt ? 3 : ok ? 1 : 2; lines[i].note = note; lines[i].to = nowSec(); if (lines[i].state == 2) nFailed++;
}
void add(const std::string& text, bool ok, const std::string& note) { std::lock_guard<std::mutex> lk(mx); Line l; l.text = text; l.note = note; l.state = ok ? 1 : 2; if (!ok) nFailed++; lines.push_back(l); }
void look(const std::function<void(const std::vector<Line>&, double, int)>& f) { std::lock_guard<std::mutex> lk(mx); f(lines, tookSec, nFailed); }
void clear() { std::lock_guard<std::mutex> lk(mx); if (!st.on) { lines.clear(); nFailed = 0; } }
void step(const std::string& stage, float part) { std::lock_guard<std::mutex> lk(mx); if (!st.on) return; st.stage = stage; if (part >= 0) st.part = std::min(1.f, part); }
void stop() { std::lock_guard<std::mutex> lk(mx); if (st.on) halt = true; }
bool stopped() { return halt; }
void many(size_t n, const std::function<void(size_t)>& f, const std::string& stage, float from, float to, int threads) {
    if (threads <= 0) threads = std::max(2, std::min(8, (int)std::thread::hardware_concurrency() / 2));
    std::atomic<size_t> next{0}, done{0}; std::vector<std::thread> th; step(stage, from);
    for (int k = 0; k < std::min<int>(threads, (int)n); k++) th.emplace_back([&] { for (;;) { size_t i = next++; if (i >= n || halt) break; f(i); size_t d = ++done; step(stage + " " + std::to_string(d) + " of " + std::to_string(n), from + (to - from) * (float)d / (float)n); } });
    for (auto& t : th) t.join();
}
}
}
