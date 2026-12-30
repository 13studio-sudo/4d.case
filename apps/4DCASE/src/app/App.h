// 4D CASE — application: documents (tabs), active tool, selection, sketch and
// form sessions, panels and the command bus used by the cmd line, Python
// add-ins and the MCP bridge.
#pragma once
#include <array>
#include <memory>
#include <vector>
#include <set>
#include <map>
#include <string>
#include <deque>
#include <functional>
#include <mutex>
#include "kernel/Document.h"
#include "render/Renderer.h"
#include "render/Camera.h"
#include "tools/Tool.h"
#include "app/Platform.h"

namespace c4d {

struct SketchSession {
    int fid = -1;                    // feature being edited
    SketchData data;
    gp_Ax3 plane;
    json planeRef;
    std::deque<std::string> undo, redo;
    int rev = 0, profRev = -1;
    std::vector<TopoDS_Face> profiles;
    bool isNew = false;
};

struct FormSession {
    int fid = -1;
    std::vector<FormObj> forms;
    int rev = 0;
    std::deque<std::string> undo, redo;     // snapshots of every form in the session
};

struct DocTab {
    std::unique_ptr<Document> doc;
    Camera cam;
    std::set<Sel> sel;
    Sel hover;
    std::unique_ptr<SketchSession> sketch;
    std::unique_ptr<FormSession> form;
    std::string workspace = "SOLID";
    int analysis = 0;                // 0 none 1 zebra 2 curvature 3 draft 4 isocurve
    V3 pullDir{0, 0, 1};
    bool clip = false; double clipPlane[4] = {0, 0, 1, 0};
    std::vector<OverlayLine> analysisLines;
    int editFeature = -1;            // feature being edited by the active tool
    int savedMarker = -1;
};

struct ApiRequest {
    std::string method;
    json params;
    std::function<void(const json&)> reply;
};

class App {
public:
    static App& get();
    int run();

    // ---- documents
    std::vector<std::unique_ptr<DocTab>> tabs;
    int active = 0;
    DocTab& tab() { return *tabs[active]; }
    Document& doc() { return *tabs[active]->doc; }
    DocTab& newTab(const std::string& name = "");
    bool openFile(const std::string& path);
    bool saveDoc(bool saveAs);
    void closeTab(int i, bool confirmed = false);
    struct ImportOpts { char fileUp = 'Z'; std::string units = "mm"; };
    static ImportOpts defaultImportOpts(const std::string& ext);
    bool importFile(const std::string& path);                        // last-used options, no pop-out (API / scripts)
    bool importFile(const std::string& path, const ImportOpts& o);
    // runs job in a worker thread while the window goes on drawing behind a box with the progress and Cancel. False: canceled or failed (err).
    // The job may not touch the design, the settings or the renderer. Inside a frame (a button) use deferred first, or it runs without the box.
    bool besideWindow(const std::string& title, const std::function<void()>& job, std::string& err);
    bool besideNow = false;
    std::string openTitle;
    bool openLog = false;                 // the list of the last opening stays on screen until the person closes it (not for files opened by script)
    bool byScript = false;                // a command from the local server is being carried out
    void importInteractive(const std::string& path);                 // pop-out with options first (UI)
    void openInteractive(const std::string& path);                   // .case → open + orientation pop-out; others → import
    bool exportFile(const std::string& path, bool selectionOnly = false, double quality = 0.8);   // quality of stl and obj; 0 = the mesh on the screen
    bool exportDrawing(const std::string& path);
    json drawing(json spec);                                         // JSON drawing description -> report

    // ---- state
    const ModelState& displayState();      // model + live sketch/form/preview
    std::set<int> tintBodies;
    int addFeature(const std::string& type, const std::string& name, const json& p);
    void afterModelChange();
    void undo();
    void redo();

    // ---- tools
    std::unique_ptr<Tool> tool;
    std::string lastTool;
    void startTool(const std::string& id);
    void endTool(bool commit);
    bool runAction(const std::string& id);

    // ---- selection
    std::set<Sel>& sel() { return tab().sel; }
    void select(const Sel& s, bool add, bool toggle);
    void clearSelection();
    std::vector<int> selectedBodies(bool allIfNone = false);
    std::string selectionMode = "window";  // window | freeform

    // ---- sketch / form sessions
    bool inSketch() { return tabs.size() && tab().sketch != nullptr; }
    void beginSketch(const json& planeRef, int existingFid = -1, bool look = true);   // look: turn the camera to the plane
    void finishSketch(bool commit = true);
    void sketchCheckpoint();
    void sketchChanged();
    SketchSession* sketch() { return inSketch() ? tab().sketch.get() : nullptr; }
    bool inForm() { return tabs.size() && tab().form != nullptr; }
    void beginForm(int existingFid = -1);
    void finishForm(bool commit = true);
    FormSession* form() { return inForm() ? tab().form.get() : nullptr; }
    std::string formSnapshot(int skipId = -1);
    void formRestore(const std::string& snap);
    void formCheckpoint(int skipId = -1);          // call before every change to the form cages (undo step)
    void setFormDisplay(int level);                // smooth preview 1 / 2 / 3 for the selected forms (all if none)
    void editFeature(int fid);

    // ---- view
    Renderer renderer;
    float vpX = 0, vpY = 0, vpW = 1, vpH = 1;      // viewport rect (screen px)
    ViewInput input;                                // last viewport input
    bool toScreen(const V3& p, ImVec2& out) const;
    bool toScreen(const gp_Pnt& p, ImVec2& out) const { return toScreen(V3(p.X(), p.Y(), p.Z()), out); }
    void fitView(bool animate = true, bool selectionOnly = false);   // selectionOnly: fit the selected bodies/sketches (all if none)
    bool zoomWindowMode = false;
    std::string pendingSketchTool;                  // sketch tool to start once Create Sketch has its plane                    // next left drag in the viewport zooms to that rectangle
    bool originVisible();                           // any origin plane shown
    void setOriginVisible(bool on);
    void lookAt(const gp_Ax3& plane);
    V3 worldUp() const;
    char upAxis() const;                            // 'X' | 'Y' | 'Z' of the active design
    void setOrientation(char axis);                 // change the active design's modeling orientation (view only)
    void homeView(Camera& cam, bool animate = true) const;   // front-right-top view for the active orientation
    bool screenshot(const std::string& path);

    // ---- command bus (cmd line / add-ins / MCP)
    json call(const std::string& method, const json& params);
    void postRequest(ApiRequest r);
    std::string runCommandLine(const std::string& line);

    // ---- ui state
    bool showSettings = false, showAbout = false, showAddins = false, showSearch = false, showBom = false, showMaterials = false, showParams = false, showMake = false, showMotion = false, showLibrary = false;
    int pendingDimEdit = -1;                        // sketch dimension to open for typing
    bool showDemo = false, showDrawingDlg = false, focusCmd = false;
    std::string settingsPage = "General";
    float titleH = 34, toolbarH = 74;
    double frameTime = 0;
    int redrawFrames = 2;
    void requestRedraw(int n = 2) { redrawFrames = std::max(redrawFrames, n); }
    std::vector<std::pair<float, float>> captionHoles; // x ranges of interactive title widgets (x0,x1)
    std::function<void()> pendingLayoutReset;

    // ---- app-styled modal dialogs (used instead of native message boxes)
    struct Modal {
        std::string title, text;
        std::vector<std::string> buttons;      // first = default (Enter), last = cancel (Esc / close box)
        std::function<void(int)> done;         // index of the pressed button
        std::function<void()> body;            // optional extra widgets between text and buttons
    };
    std::vector<Modal> modals;
    void ask(const std::string& title, const std::string& text, std::vector<std::string> buttons, std::function<void(int)> done,
             std::function<void()> body = nullptr);
    bool quitConfirmed = false;
    int serverPort = 0;                             // API port in use (settings, or CASE4D_PORT_OVERRIDE)

    // ---- session mode, chosen in the start window: manual (offline), or MCP for Claude or an open source model (local API server)
    std::vector<std::string> args;                  // command line (--mcp / --offline skip the start window)
    bool offline = false;                           // no API server, no Claude, no loop, nothing opened on the network
    bool sessionStarted = false;
    void startSession(bool mcp);
    bool allowNet(const char* what);                // false (with a log line) in an offline session
    bool capturingKey = false;                      // Settings > Keyboard is waiting for a key: shortcuts paused
    // body groups (0.0.22): bodies made while a group is active join it; the API "group" parameter overrides it for one call
    std::string activeGroup;
    std::string pendingGroup;
    std::string groupBodies(const std::vector<int>& ids, std::string name = "");   // put bodies in a (new) group, returns its name
    std::vector<int> groupMembers(const std::string& g);
    std::string groupPath(const std::string& g);
    std::string groupInto(const std::string& path, const std::string& parent);
    void groupRepath(const std::string& from, const std::string& to);
    // screenshots never show the mouse-hover highlight: hover is suppressed until this time, and a shot waits for a clean frame
    double noHoverUntil = 0; bool lastFrameHoverFree = true;
    std::vector<int> blinkBodies; double blinkFrom = -1;   // Find in browser: these rows blink with an amber frame (blinkFrom < 0: not drawn yet)
    int revealBody = -1;                            // double-clicked in the viewport: the browser opens Bodies and scrolls to it
    double spinStart = 0, spinUntil = 0; int spinFrames = 0;   // view.spin benchmark: orbit every frame, count frames
    bool suppressGizmo = false;                     // this press is a double-click on a form edge: the gizmo must not grab it
    bool agentPanelHovered = false;                 // AGENT panel under the mouse (a dropped picture is attached there)
    bool agentPanelFocused = false;                 // AGENT panel has the keyboard focus (it handles Ctrl+V itself)
    float agentPanelX0 = 0, agentPanelX1 = 0;       // AGENT panel left / right edge (fit view keeps the design clear of it)
    bool agentShowChat = false;                     // switch the AGENT panel to its Chat tab
    double agentNextStep = 0;
    bool frameBox = false; V3 frameMin, frameMax;     // next fitView frames this box (view.frame)
    std::string tipsTitle, tipsText, tipsStep;      // TIPS panel (tutorials and agents explain what they do)
    int tipsRev = 0;                       // tempo: the next design command from the agent runs after this time
    bool resetPanelPos = false;
    float canvasFade = 1.f;                          // canvas.fade {k}: 0..1 times every canvas alpha (not saved)
    bool camLock = false; V3 camLockTarget{0, 0, 0}; double camLockDist = 0, camLockShift = -1;   // view.lock: fixed aim point and distance (films: no zoom, no drift)
    void applyCamLock();
    void panelShift(double& shift, double& freeW) const;
    float agentLift = 0, agentHeight = 0;            // agent.place {lift, height}: screen px above the default spot, panel height (0 = default)                     // place floating panels (AGENT) at their defaults once
    bool showWelcome = false, welcomeFocused = false;   // tutorial pager
    bool controlFirst = false;                       // drawn as at the very first start (ui.window first: true), for pictures
    bool showControl = false;                        // the start choice: who controls the app
    int welcomePage = 0;
    std::vector<std::function<void()>> deferred;   // run at the start of the next frame

    // ---- integration
    std::vector<std::unique_ptr<plat::Process>> processes;
    bool spawnPython(const std::string& script, const std::string& name, const std::vector<std::string>& args = {});
    void askClaude(const std::string& prompt);
    // true in an MCP session; otherwise a message box says why <what> needs MCP and offers to pick / turn it on (then runs <then>)
    bool needMcp(const std::string& what, std::function<void()> then = nullptr);
    void openClaudeConsole();                       // PowerShell + Claude Code with the 4dcase MCP server (sign in there)
    std::string writeMcpConfig();
    std::string claudeExe() const;
    std::vector<std::pair<std::string, std::string>> addinCommands; // id, label (from add-ins)
    std::deque<json> addinEvents;

private:
    std::mutex reqMx;
    std::deque<ApiRequest> requests;
    ModelState displayCache;
    std::array<size_t, 8> dcStamp{};             // what displayCache was copied from
    bool displayDirty = true;
    void frame();
public:
    bool uiFrame(int w, int h, double dt, std::vector<unsigned char>& rgba);   // the whole window, drawn at any size into memory (ui.film)
    bool layoutNow = false;                  // lay the panels out again for the present window and interface size (films)
    int filmW = 0, filmH = 0; double filmDt = 1.0 / 60; std::vector<unsigned char>* filmPx = nullptr;
private:
    void processRequests();
    void pollProcesses();
    void handleShortcuts();
    void initImGui();
    void applyTheme();
    void loadFonts();
    float fontsBuiltFor = 0;
    std::string fontsBuiltTheme;
};

std::string toolHotkeyLabel(const ToolDef& d);
bool keyMatches(const std::string& key);   // key string vs current ImGui input
// application shortcuts (not toolbar tools): id, label, default key. Users remap them (and tool hotkeys) in
// Settings > Keyboard; overrides live in Settings::keymap ("" = no shortcut).
struct AppShortcut { std::string id, label, def; };
const std::vector<AppShortcut>& appShortcuts();
std::string appKey(const std::string& id);
const std::vector<std::pair<std::string, int>>& keyNames();   // key name <-> ImGuiKey, for keyMatches and key capture

} // namespace c4d
