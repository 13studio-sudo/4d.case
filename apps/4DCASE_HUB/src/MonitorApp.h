// 4D CASE HUB - the dashboard UI (4D CASE CFD look: title bar, workspace tabs, toolbar, docked panels)
#pragma once
#include "Collector.h"
#include "Library.h"
#include "Tools.h"
#include "app/Icons.h"
#include "C4dSuite.h"
#include <nlohmann/json.hpp>
#include <functional>
#include <map>
#include <set>
#include <vector>
#include <memory>
#include <string>

struct HWND__;
struct ImGuiContext;
struct ImGuiDockNode;
struct ImGuiTextBuffer;

class MonitorApp {
public:
    bool init(HWND__* hwnd);
    void frame();
    void shutdown();
    bool titleBarHit(float x, float y) const;
    bool wantsClose() const { return close_; }
    void requestClose() { close_ = true; }
    void openAbout() { showAbout_ = true; }
    void openControl() { showControl_ = true; }
    void openSettings(const char* page = nullptr) { showSettings_ = true; if (page) settingsPage_ = page; }
    void resetLayout() { layoutReset_ = true; }
    void loadSettings(float windowsScale);
    void beforeFrame();                  // before ImGui::NewFrame()
    bool openToolsAtStart() const { return openToolsAtStart_; }
    Collector collector;
    Library library;
    Tools tools;
    bool headless = false;
    std::vector<std::string> hideWords;   // --shot --public "a,b": a picture for others, without the PC name, its folders and these projects
    void hideLoading() { loadHidden_ = true; }
    bool loadingVisible() const { return loading_; }   // the ring turns: the window draws at full rate
    // panels (MonitorDock.cpp)
    void readPanelLine(const char* line);
    void writePanels(const char* type, ImGuiTextBuffer* b);
    void panelMenuItems(ImGuiContext* ctx, ImGuiDockNode* node);

private:
    struct Panel { const char* label; const char* window; bool* show; int level; };
    std::vector<Panel> panels_;
    std::set<unsigned> collapsed_, built_;    // dock nodes
    std::map<unsigned, float> sizeBefore_;    // their size before
    std::string shownBefore_;
    bool showTile_[3] = {true, true, true}, rebuild_ = false;
    float panelTop_ = 0, summaryLines_ = 15.5f;
    std::vector<Panel>& panels();
    void initPanels();
    bool canCollapse(ImGuiDockNode* node) const;
    void toggleCollapse(ImGuiDockNode* node);
    float collapsedSize(ImGuiDockNode* n, int axis) const;
    void applyCollapse(ImGuiDockNode* n);
    void expandAll();
    bool beginPanel(const char* name, bool* show, int flags = 0);
    unsigned hostDock(const char* name) const;
    void beginHost(const char* dockName, bool open, float w, float h, const std::function<void(unsigned)>& build);
    bool restsWith(const char* window, const char* dockName, bool hostOpen) const;
    bool coveredByPanel(float x0, float y0, float x1, float y1) const;
    void panelViewMenu();
    void trackPanels();
    enum Filter { All, Running, Queued, Finished, Apps };
    uint32_t selectedApp_ = 0, closeApp_ = 0;   // a row of the list that is an app
    bool closeAsk_ = false;
    HWND__* hwnd_ = nullptr;
    std::shared_ptr<const Snapshot> snap_;
    std::string selected_;
    Filter filter_ = All;
    bool close_ = false, firstLayout_ = true, layoutReset_ = false;
    bool showTools_ = true, showMcp_ = true;
    std::string toolMsg_, lastToolMsg_;
    double toolMsgAt_ = 0;
    bool showRunProc_ = true, showLibrary_ = true, showStorage_ = true, onlyResults_ = true;
    std::string selectedCase_, stopKey_, stopMsg_;
    bool stopAsk_ = false;
    int64_t stopMsgAt_ = 0;
    char libFilter_[64] = {0};
    struct DirEntry { std::string name, path; bool dir; uint64_t size; int64_t mtime; };
    std::map<std::string, std::vector<DirEntry>> dirCache_;
    bool showRuns_ = true, showDetails_ = true, showPlan_ = true, showProgress_ = true, showLog_ = true;
    bool showHelp_ = false, showAbout_ = false, follow_ = true;
    char logFilter_[64] = {0};
    float titleH_ = 0, titleDragX0_ = 0, titleDragX1_ = 0;
    int frameNo_ = 0;
    bool loading_ = false, loadHidden_ = false, loadSeen_ = false;   // the "Loading your cases" window of the first start
    double loadDoneAt_ = -1;
    float loadRect_[4] = {0, 0, 0, 0};

    const Job* selectedJob() const;
    void drawTitleBar();
    void drawTabs();
    void drawToolbar();
    void drawRuns();
    void drawDetails();
    void drawPlan();
    void drawProgress();
    void drawLog();
    void drawHelp();
    void drawAbout();              // MonitorSuite.cpp
    void drawControl();
    void controlPage();
    c4dui::ControlUi& controlUi();
    const std::vector<c4dui::Command>& commands();   // File and View commands with a key
    void exportPreset(const std::string& path);
    void importPreset(const std::string& path);
    void drawRunProcess();
    void appTip(const BackgroundApp& a);        // its picture and facts
    void appMenu(const BackgroundApp& a);
    void drawAppDetails(const BackgroundApp& a);
    void drawCloseConfirm();
    void freePictures();
    const BackgroundApp* selectedAppInfo() const;
    std::shared_ptr<const ToolsSnapshot> tools_;
    void drawTools();
    void toolsModeButton();
    void drawAllApps(const ToolsSnapshot* ts, float w, float h);
    void drawAppBox(const ToolInfo* tool, const BackgroundApp* app, bool named);
    const BackgroundApp* boxApp(const ToolsSnapshot& ts, size_t i) const;
    bool allApps_ = false, toolsOverlay_ = false;   // TOOLS: every open app in one line instead of three boxes
    uint32_t pick_[3] = {0, 0, 0};                  // the app picked in the list of each box
    float modeRect_[4] = {0, 0, 0, 0};              // where the two mode buttons are
    // File, View and SETTINGS, as in 4D CASE (MonitorSettings.cpp)
    bool showSettings_ = false, openToolsAtStart_ = false;
    ImVec2 itemSpacing_{6, 5};
    bool showControl_ = false;     // the start choice: manual, Claude, open source model
    std::string settingsPage_;     // SETTINGS opens on this page
    std::string settingsMsg_, savedSettings_, newLayout_;
    double savedAt_ = 0;
    void saveSettings();
    nlohmann::json settingsJson() const;
    bool readSettings(const nlohmann::json& j);
    void fileMenu();
    void viewMenu();
    void drawSettings();
    void note(const std::string& s) const;
    void makePublic();
    float uiScale() const, iconSize() const, toolbarHeight() const;
    bool toolIcon(const char* id, Icon icon, float size, bool active = false, const char* tip = nullptr, bool enabled = true);
    void drawMcp();
    void hideThumbnails();
    void drawStopConfirm();
    void drawLoading();
    void drawLibrary();
    std::string scanText();
    void drawStorage();
    void dirTree(const std::string& path, int depth);
    const CaseInfo* selectedCaseInfo() const;
    std::shared_ptr<const LibrarySnapshot> lib_;
    void openPath(const std::string& p, bool notepad = false);
};
