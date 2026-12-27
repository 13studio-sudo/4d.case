#include "app/Agent.h"
#include "app/App.h"
#include "app/Platform.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Util.h"
#include <glad/glad.h>
#include "stb_image.h"
#include "stb_image_write.h"
#include <set>
#include <filesystem>

namespace c4d {

Agent& agent() { static Agent a; return a; }

bool isAgentReadOnly(const std::string& m) {
    static const std::set<std::string> ro = {
        "help", "app.status", "app.log", "app.errors", "app.screenshot", "app.settings", "feature.list", "feature.get", "feature.types",
        "body.list", "sketch.get", "sketch.profiles", "select.get", "tool.list", "timeline.branches", "doc.list", "loop.status", "events.poll",
        "agent.ask", "agent.plan", "agent.status", "agent.send", "agent.say", "agent.inbox", "agent.pick", "test.start", "test.stop", "test.status", "test.chapter", "param.list",
        "log", "view.fit", "view.home", "view.set", "view.persp", "select", "select.clear", "feature.rename", "body.props", "body.visible", "body.group", "body.rename", "tips.show", "tips.hide", "ui.present", "ui.rects", "view.project", "view.orbit", "view.frame",
        "canvas.visible", "app.perf", "group.list", "group.tree", "analyze.continuity", "asm.get", "asm.values", "asm.point", "asm.check", "asm.gap", "asm.screws", "part.walls", "view.lock", "view.origin", "view.analysis", "drive.start", "drive.end", "drive.release", "drive.pause", "drive.run", "drive.status"};
    return ro.count(m) > 0;
}

// how the agent works with the designer (appended to Claude Code's system prompt; one line, no double quotes)
static const char* kAgentBrief =
    "You are the design agent inside 4D CASE, a parametric 3D CAD modeler, working live with an industrial designer who watches the viewport while you build. "
    "Work in two phases. PHASE 1 - BRIEF: until the goal is clear, ask the designer short questions with the mcp__4dcase__ask_user tool "
    "(one question per call, 2 to 4 clickable options, put the recommended option first and say why in its description). After calling ask_user, end your turn "
    "and wait: the answer arrives as the next message. Cover what the product is for, overall size and scale (1:1 means real size in millimeters), key proportions, "
    "style, level of detail, and which reference image views to trust. Then post the build plan with mcp__4dcase__plan (short ordered tasks) and ask for a go-ahead. "
    "PHASE 2 - BUILD: work through the plan one task at a time and update the task statuses with mcp__4dcase__plan as you go. Build in small visible steps, one "
    "feature per command, so the designer can follow every step in HISTORY; rename each feature for what it is (command feature.rename). After each task take a "
    "screenshot, check the result against the references and fix problems before moving on. Reference images the designer attached are local image files: open "
    "them with the Read tool. To trace over one, place it in the design with the command canvas {path, plane, w} (w = real width in mm). Use millimeters. "
    "Keep your text replies short and concrete; the designer sees every command you run.";

bool Agent::running() const { return proc != nullptr; }
double Agent::clock() const { return t0 > 0 ? nowSec() - t0 : 0; }

void Agent::add(AgentMsg m) { m.t = clock(); msgs.push_back(std::move(m)); rev++; App::get().requestRedraw(2); }

static std::string winPath(std::string p) { for (auto& c : p) if (c == '/') c = '\\'; return p; }

static void freeTex(AgentImage& im) {
    for (unsigned* t : {&im.tex, &im.thumb}) if (*t) { GLuint g = *t; glDeleteTextures(1, &g); *t = 0; }
}

// area-averaged reduction (thin lines of drawings stay visible instead of breaking up)
static std::vector<unsigned char> shrink(const unsigned char* src, int w, int h, int maxSide, int& ow, int& oh) {
    double f = std::min(1.0, maxSide / (double)std::max(w, h));
    ow = std::max(1, (int)std::lround(w * f)); oh = std::max(1, (int)std::lround(h * f));
    std::vector<unsigned char> out((size_t)ow * oh * 4);
    for (int y = 0; y < oh; y++) {
        int y0 = (int)((double)y * h / oh), y1 = std::max(y0 + 1, (int)((double)(y + 1) * h / oh));
        for (int x = 0; x < ow; x++) {
            int x0 = (int)((double)x * w / ow), x1 = std::max(x0 + 1, (int)((double)(x + 1) * w / ow));
            double acc[4] = {0, 0, 0, 0}; int n = 0;
            for (int yy = y0; yy < y1 && yy < h; yy++) for (int xx = x0; xx < x1 && xx < w; xx++) { const unsigned char* p = src + ((size_t)yy * w + xx) * 4; for (int k = 0; k < 4; k++) acc[k] += p[k]; n++; }
            for (int k = 0; k < 4; k++) out[((size_t)y * ow + x) * 4 + k] = (unsigned char)(acc[k] / std::max(1, n) + 0.5);
        }
    }
    return out;
}

static unsigned makeTex(const unsigned char* rgba, int w, int h) {
    GLuint t = 0; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static std::string agentDir() { std::string d = Paths::temp() + "/agent"; std::error_code ec; std::filesystem::create_directories(P(d), ec); return d; }

bool Agent::attachPixels(const std::vector<unsigned char>& rgba, int w, int h, const std::string& path) {
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * h * 4) return false;
    if (!stbi_write_png(path.c_str(), w, h, 4, rgba.data(), w * 4)) { Log::error("AGENT: cannot save %s", path.c_str()); return false; }
    AgentImage im; im.path = path; im.w = w; im.h = h;
    int pw, ph, tw, th;
    auto prev = shrink(rgba.data(), w, h, 480, pw, ph); im.tex = makeTex(prev.data(), pw, ph);
    auto th_ = shrink(prev.data(), pw, ph, 200, tw, th); im.thumb = makeTex(th_.data(), tw, th);
    pending.push_back(im); rev++; App::get().requestRedraw(2);
    Log::info("AGENT: image attached (%d x %d) %s", w, h, path.c_str());
    return true;
}

static std::string newImagePath() {
    static int n = 0;
    return agentDir() + "/image_" + timeStamp(true) + strf("_%d.png", ++n);
}

bool Agent::pasteClipboard() {
    std::vector<unsigned char> px; int w = 0, h = 0;
    if (plat::clipboardImage(px, w, h)) return attachPixels(px, w, h, newImagePath());
    bool any = false;
    for (auto& f : plat::clipboardFiles()) any |= attachFile(f);
    return any;
}

bool Agent::attachFile(const std::string& path) {
    std::string e = lower(fileExt(path));
    if (e != "png" && e != "jpg" && e != "jpeg" && e != "bmp" && e != "gif" && e != "tga") return false;
    std::string data; if (!readFile(path, data)) return false;
    int w = 0, h = 0, c = 0;
    unsigned char* px = stbi_load_from_memory((const unsigned char*)data.data(), (int)data.size(), &w, &h, &c, 4);
    if (!px) { Log::warn("AGENT: cannot read image %s", path.c_str()); return false; }
    std::vector<unsigned char> v(px, px + (size_t)w * h * 4); stbi_image_free(px);
    return attachPixels(v, w, h, newImagePath());   // a copy in temp/agent keeps the session reproducible
}

void Agent::removePending(int i) { if (i >= 0 && i < (int)pending.size()) { freeTex(pending[i]); pending.erase(pending.begin() + i); rev++; } }

void Agent::stop() {
    if (!proc) return;
    proc->kill(); proc.reset();
    AgentMsg m; m.kind = AgentMsg::Info; m.text = "Stopped."; add(m);
}

void Agent::say(const std::string& text, const std::vector<std::string>& images) {
    if (!running()) external = true;
    if (t0 <= 0) t0 = nowSec();
    AgentMsg m; m.kind = AgentMsg::Text; m.text = text;
    for (auto& path : images) {
        std::string data; if (!readFile(path, data)) { Log::warn("AGENT: cannot read %s", path.c_str()); continue; }
        int w = 0, h = 0, c = 0;
        unsigned char* px = stbi_load_from_memory((const unsigned char*)data.data(), (int)data.size(), &w, &h, &c, 4);
        if (!px) continue;
        AgentImage im; im.path = path; im.w = w; im.h = h;
        int pw, ph, tw, th;
        auto prev = shrink(px, w, h, 480, pw, ph); im.tex = makeTex(prev.data(), pw, ph);
        auto t2 = shrink(prev.data(), pw, ph, 200, tw, th); im.thumb = makeTex(t2.data(), tw, th);
        stbi_image_free(px);
        m.images.push_back(im);
    }
    add(m);
}

static std::string shortJson(const json& j, size_t n = 140) {
    std::string s;
    if (j.is_object()) for (auto& kv : j.items()) { s += (s.empty() ? "" : " ") + kv.key() + "=" + (kv.value().is_string() ? kv.value().get<std::string>() : kv.value().dump()); }
    else s = j.dump();
    if (s.size() > n) s = s.substr(0, n) + "...";
    return s;
}

std::string agentStepText(const std::string& method, const json& params) {
    if (method == "cmd") return jget(params, "line", std::string());
    std::string s = method;
    std::string a = shortJson(params, 120);
    return a.empty() || a == "{}" || a == "null" ? s : s + "  " + a;
}

void Agent::step(const std::string& text) { AgentMsg m; m.kind = AgentMsg::Step; m.text = text; add(m); steps++; }
void Agent::info(const std::string& text) { if (t0 <= 0) t0 = nowSec(); AgentMsg m; m.kind = AgentMsg::Info; m.text = text; add(m); }

json Agent::inbox() {
    json a = json::array();
    int n = 0;
    for (auto& m : msgs) {
        if (m.kind != AgentMsg::User) continue;
        if (n++ < inboxRead) continue;
        json j = {{"text", m.text}, {"t", m.t}};
        json im = json::array(); for (auto& i : m.images) im.push_back(winPath(i.path)); j["images"] = im;
        a.push_back(j);
    }
    inboxRead = n;
    return a;
}

std::string Agent::pick(App& app, int i, const json& options) {
    if (i < 0) for (int k = (int)msgs.size() - 1; k >= 0; k--) if (msgs[k].kind == AgentMsg::Ask && !msgs[k].answered) { i = k; break; }
    if (i < 0 || i >= (int)msgs.size() || msgs[i].kind != AgentMsg::Ask) throw std::runtime_error("no open question");
    msgs[i].picked.clear();
    for (auto& o : options) {
        if (o.is_number_integer()) msgs[i].picked.push_back(o.get<int>());
        else for (size_t k = 0; k < msgs[i].options.size(); k++) if (msgs[i].options[k].label == o.get<std::string>()) msgs[i].picked.push_back((int)k);
    }
    if (msgs[i].picked.empty()) throw std::runtime_error("no such option");
    answer(app, i);
    return "answered";
}

void Agent::reset() {
    stop();
    for (auto& m : msgs) for (auto& im : m.images) freeTex(im);
    for (auto& im : pending) freeTex(im);
    msgs.clear(); plan.clear(); pending.clear(); sessionId.clear(); t0 = 0; steps = 0; rev++; external = false; inboxRead = 0;
}

static std::string oneLine(std::string s) {
    for (auto& c : s) { if (c == '\r' || c == '\n' || c == '\t') c = ' '; if (c == '"') c = '\''; }
    return s;
}


void Agent::send(App& app, const std::string& text0, int answering) {
    std::string text = trim(text0);
    if (text.empty() && pending.empty()) return;
    if (running()) { AgentMsg m; m.kind = AgentMsg::Error; m.text = "The agent is still working - wait, or press Stop."; add(m); return; }
    if (t0 <= 0) t0 = nowSec();
    // a typed message answers every open question; a clicked option answers only its own card
    if (answering < 0) for (auto& m : msgs) if (m.kind == AgentMsg::Ask) m.answered = true;
    AgentMsg u; u.kind = AgentMsg::User; u.text = text; u.images = std::move(pending); pending.clear();
    std::vector<std::string> paths; for (auto& im : u.images) paths.push_back(winPath(im.path));
    add(u);
    if (external) return;   // an agent connected through MCP reads it with agent.inbox / wait_for_designer
    if (!app.allowNet("AGENT")) { AgentMsg m; m.kind = AgentMsg::Error; m.text = app.sessionStarted ? "Manual mode: Enable MCP (top of this panel) to talk to the agent." : "Choose Claude in the start window to talk to the agent."; add(m); return; }
    std::string exe = app.claudeExe();
    if (exe.empty()) {
        AgentMsg m; m.kind = AgentMsg::Error;
        m.text = "Claude Code is not installed. Install it (https://code.claude.com/docs/en/setup) or set its path in SETTINGS > Control, then sign in once with Claude + MCP.";
        add(m); return;
    }
    std::string prompt = oneLine(text.empty() ? "Here is a reference image." : text);
    if (!paths.empty()) {
        prompt += " | Reference image" + std::string(paths.size() > 1 ? "s" : "") + " attached by the designer (local files - open with the Read tool): ";
        for (size_t i = 0; i < paths.size(); i++) prompt += (i ? " ; " : "") + paths[i];
    }
    if (prompt.size() > 6000) prompt = prompt.substr(0, 6000);
    std::string cfg = app.writeMcpConfig();
    std::string cmd = "\"" + exe + "\" -p \"" + prompt + "\" --output-format stream-json --verbose --mcp-config \"" + cfg +
                      "\" --allowedTools \"mcp__4dcase,Read\" --append-system-prompt \"" + oneLine(kAgentBrief) + "\"";
    if (!sessionId.empty()) cmd += " --resume " + sessionId;
    auto p = std::make_unique<plat::Process>();
    p->name = "agent";
    if (!p->start(cmd, c4dfolder::ready() ? c4dfolder::root() : Paths::root())) { AgentMsg m; m.kind = AgentMsg::Error; m.text = "Cannot start Claude Code (" + exe + ")."; add(m); return; }
    p->closeInput();
    proc = std::move(p);
    external = false;
    runStart = nowSec();
    Log::cmd("agent: %s%s", text.c_str(), paths.empty() ? "" : strf("  [%d image(s)]", (int)paths.size()).c_str());
}

void Agent::answer(App& app, int i) {
    if (i < 0 || i >= (int)msgs.size() || msgs[i].kind != AgentMsg::Ask || msgs[i].answered || msgs[i].picked.empty()) return;
    std::string a;
    for (int k : msgs[i].picked) if (k >= 0 && k < (int)msgs[i].options.size()) a += (a.empty() ? "" : ", ") + msgs[i].options[k].label;
    std::string q = msgs[i].text;
    msgs[i].answered = true;
    send(app, a + "   (answer to: " + q + ")", i);
}


void Agent::handleLine(App& app, const std::string& line) {
    json j;
    try { j = json::parse(line); } catch (...) {
        if (!trim(line).empty()) { AgentMsg m; m.kind = startsWith(lower(line), "error") ? AgentMsg::Error : AgentMsg::Info; m.text = line.substr(0, 600); add(m); }
        return;
    }
    std::string type = jget(j, "type", std::string());
    if (j.contains("session_id") && j["session_id"].is_string()) sessionId = j["session_id"];
    if (type == "assistant" && j.contains("message")) {
        for (auto& c : j["message"].value("content", json::array())) {
            std::string ct = jget(c, "type", std::string());
            if (ct == "text") {
                std::string t = trim(jget(c, "text", std::string()));
                if (!t.empty()) { AgentMsg m; m.kind = AgentMsg::Text; m.text = t; add(m); }
            } else if (ct == "tool_use") {
                std::string name = jget(c, "name", std::string());
                if (startsWith(name, "mcp__4dcase__")) name = name.substr(13);
                json in = c.value("input", json::object());
                if (name == "ask_user" || name == "plan") continue;   // shown as their own cards
                AgentMsg m; m.kind = AgentMsg::Step;
                if (name == "command") { m.text = jget(in, "method", std::string("?")) + "  " + shortJson(in.value("params", json::object())); steps++; }
                else if (name == "cmdline") { m.text = jget(in, "line", std::string()); steps++; }
                else if (name == "Read") m.text = "look at " + fileName(jget(in, "file_path", std::string()));
                else m.text = name + (in.empty() ? "" : "  " + shortJson(in));
                add(m);
            }
        }
    } else if (type == "user" && j.contains("message")) {
        for (auto& c : j["message"].value("content", json::array())) {
            if (jget(c, "type", std::string()) != "tool_result" || !jget(c, "is_error", false)) continue;
            std::string t;
            if (c.contains("content") && c["content"].is_string()) t = c["content"];
            else if (c.contains("content") && c["content"].is_array()) for (auto& x : c["content"]) if (x.contains("text")) t += x["text"].get<std::string>();
            AgentMsg m; m.kind = AgentMsg::Error; m.text = "step failed: " + t.substr(0, 300); add(m);
        }
    } else if (type == "result") {
        bool err = jget(j, "is_error", false) || jget(j, "subtype", std::string("success")) != "success";
        AgentMsg m; m.kind = err ? AgentMsg::Error : AgentMsg::Info;
        double secs = jget(j, "duration_ms", 0.0) / 1000.0;
        m.text = err ? "The agent stopped: " + jget(j, "result", jget(j, "subtype", std::string("error")))
                     : strf("Turn done - %.0f s, %d turns.", secs, jget(j, "num_turns", 0));
        add(m);
    }
    (void)app;
}

void Agent::poll(App& app) {
    if (!proc) return;
    for (auto& l : proc->takeLines()) handleLine(app, l);
    if (!proc->running()) {
        for (auto& l : proc->takeLines()) handleLine(app, l);
        int code = proc->exitCode();
        proc.reset();
        if (code != 0 && (msgs.empty() || msgs.back().kind != AgentMsg::Error)) { AgentMsg m; m.kind = AgentMsg::Error; m.text = strf("Claude Code exited with code %d (signed in? Claude + MCP opens a console for /login).", code); add(m); }
    }
}

std::string Agent::ask(const json& p) {
    if (!running()) external = true;
    if (t0 <= 0) t0 = nowSec();
    AgentMsg m; m.kind = AgentMsg::Ask;
    m.text = jget(p, "question", std::string("?"));
    m.multi = jget(p, "multi", false);
    for (auto& o : p.value("options", json::array())) {
        AgentOption op;
        if (o.is_string()) op.label = o.get<std::string>();
        else { op.label = jget(o, "label", std::string()); op.desc = jget(o, "description", std::string()); }
        if (!op.label.empty()) m.options.push_back(op);
    }
    if (m.options.empty()) throw std::runtime_error("ask_user needs 2-4 options");
    add(m);
    return "Shown to the designer as clickable options in the AGENT panel. End your turn now; the answer arrives as the next message.";
}

std::string Agent::setPlan(const json& p) {
    if (!running()) external = true;
    if (t0 <= 0) t0 = nowSec();
    bool first = plan.empty();
    std::vector<AgentTask> v;
    for (auto& t : p.value("tasks", json::array())) {
        AgentTask a;
        if (t.is_string()) { a.title = t.get<std::string>(); a.status = "pending"; }
        else { a.title = jget(t, "title", std::string()); a.status = lower(jget(t, "status", std::string("pending"))); }
        if (a.status != "done" && a.status != "active") a.status = "pending";
        if (!a.title.empty()) v.push_back(a);
    }
    plan = v; rev++;
    if (first && !plan.empty()) { AgentMsg m; m.kind = AgentMsg::Info; m.text = strf("Plan posted: %d tasks (shown at the top).", (int)plan.size()); add(m); }
    int done = 0; for (auto& t : plan) done += t.status == "done";
    return strf("plan shown: %d / %d done", done, (int)plan.size());
}

json Agent::transcript() const {
    static const char* kinds[] = {"user", "agent", "step", "ask", "info", "error"};
    json a = json::array();
    for (auto& m : msgs) {
        json j = {{"t", std::round(m.t * 10) / 10}, {"kind", kinds[m.kind]}, {"text", m.text}};
        if (!m.images.empty()) { json im = json::array(); for (auto& i : m.images) im.push_back(i.path); j["images"] = im; }
        if (m.kind == AgentMsg::Ask) { json o = json::array(); for (auto& x : m.options) o.push_back(x.label); j["options"] = o; j["picked"] = m.picked; }
        a.push_back(j);
    }
    return a;
}

} // namespace c4d
