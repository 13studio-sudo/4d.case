// 4D CASE RENDERING application: owns the scene, the renderer and every panel.
// The UI mirrors 4D CASE (title bar with File / View, workspace tabs, ribbon of tool groups, BROWSER on the
// left, the Viewport with a view cube and navigation bar, LIBRARY and PROPERTIES panels).
#pragma once
#include "scene/Scene.h"
#include "scene/Materials.h"
#include "io/Importer.h"
#include "render/PathTracer.h"
#include "render/Denoiser.h"
#include "render/RenderJob.h"
#include "render/BlenderBridge.h"
#include "io/StickerGrab.h"
#include "ui/C4dSuite.h"
#include <imgui.h>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <thread>

struct GLFWwindow;
struct GLFWmonitor;
#include <nlohmann/json_fwd.hpp>

namespace cr {

// What is selected (one thing at a time, like 4D CASE's browser)
struct Selection {
    enum Kind { None, Model, Part, Light, Floor, Environment, Camera, Material, Decal } kind = None;
    int index = -1;
    bool is(Kind k, int i = -1) const { return kind == k && (i < 0 || index == i); }
};

// Undo snapshot: everything except the mesh data
struct StudioState {
    std::vector<Material> materials;
    struct PartState { int material; bool visible; glm::mat4 xform; };
    std::vector<PartState> parts;
    std::vector<StudioLight> lights;
    Floor floor; Environment env; StudioSet set; Camera camera; RenderSettings settings; glm::mat4 modelXform;
    std::vector<SavedView> views;
    std::vector<Decal> decals;
};

struct LogLine { double t; std::string text; int level; }; // 0 info, 1 warning, 2 error

// SETTINGS of this app. Theme, colours, sizes, toolbox and keys are in c4dui::look(), the same in every 4D CASE app.
struct UiSettings {
    bool invertZoom = true;        // wheel up zooms out, as in 4D CASE
    float wheelZoomSpeed = 1.f;
    bool startWithSample = true;
    int previewDivisor = 3;        // interactive preview resolution 1/2 .. 1/4
    int previewBounces = 4;
    bool previewFilter = true;
    float moveSnap = 0.05f, rotateSnap = 15.f;
    std::string renderDir;         // empty = the default renders folder in Documents
    std::string blenderPath;       // empty = bundled
    bool mcpEnabled = false;       // the local server is on; follows c4dui::control()
    int mcpPort = 47410;
};

class App {
public:
    bool init(GLFWwindow* win, const std::string& exeDir, const std::string& startFile, std::string& err);
    void frame();               // one UI frame (called between ImGui::NewFrame and Render)
    void shutdown();
    bool wantsClose() const { return quit_; }
    void requestClose();
    void onDrop(const std::vector<std::string>& paths);
    // automation used by the tests (--selftest)
    bool selfTest(std::string& report);

    // ---- state shared with the panels
    Scene scene;
    MaterialLibrary library;
    PathTracer tracer;
    Denoiser denoiser;
    RenderJob job;
    BlenderBridge blender;
    Selection sel;
    std::string exeDir, rootDir, resDir, userDir;

    // fonts
    ImFont* fontUI = nullptr;
    ImFont* fontBold = nullptr;
    ImFont* fontMono = nullptr;

    // ---- actions
    void newScene();
    bool openScene(const std::string& path);
    bool saveScene(bool saveAs);
    void importModelAsync(const std::string& path, const ImportOptions& opt, bool replace);
    void addLight(LightType t);
    void deleteSelection();
    void duplicateSelection();
    void assignMaterial(int partIndex, const Material& m);
    void assignMaterialToSelection(const Material& m);
    void fitView();
    void setStandardView(int which);   // 0 front 1 back 2 left 3 right 4 top 5 home
    void pushUndo();
    void undo();
    void redo();
    void log(const std::string& s, int level = 0);
    void markDirty() { dirty_ = true; }
    void syncForPick(bool wait);
    void settleSticker(int i);          // rewrite a sticker's position to where its part stands now
    void screenshot();
    void applyStudioPreset(int preset); // index into studioNames()
    bool loadStudioFile(const std::string& path);
    bool saveStudioFile(const std::string& path);
    std::string dataDir(const std::string& sub) const;     // <settings folder>/<sub>, or <work folder>/4DCASE_RENDERING/<sub> with MCP
    void outputFolders();                                  // where pictures and films go by default
    void rotateStudio(float degrees);    // turns every light / wall around the vehicle
    // stickers
    void beginStickerPlacement(const std::string& image);   // the next click on the vehicle places it
    bool placeSticker(const std::string& image, ImVec2 mouse, int* outIndex = nullptr);
    bool pickAt(ImVec2 mouse, PickResult& out);
    bool pickRay(glm::vec3 worldOrigin, glm::vec3 worldDir, PickResult& out);   // any ray (API placement)
    void deleteSticker(int i);
    void duplicateSticker(int i);
    // STICKER GRABBER (Grabber.cpp): cut stickers out of a reference photo and place them where they are in the photo
    struct GrabItem {
        std::string name;
        glm::ivec4 box{0};          // in reference-image pixels
        CutoutOptions opt;
        Image cut;
        glm::ivec4 trimmed{0};
        glm::vec3 removed{0};
        unsigned int tex = 0;
        bool dirty = true;
        std::string png;            // saved file
        std::string part;           // optional: only this part when placing
    };
    struct Grabber {
        std::string refPath;
        Image ref;
        unsigned int refTex = 0;
        float previewScale = 1.f;   // API preview pixels -> reference pixels
        std::vector<GrabItem> items;
        glm::ivec4 vehicleBox{0};
        bool hasVehicleBox = false;
        int side = 0;               // 0 +Z, 1 -Z, 2 +X, 3 -X, 4 top
        bool flip = false, mirror = false;
        float zoom = 0.f;           // 0 = fit
        ImVec2 pan{0, 0};
        int tool = 0;               // 0 draw sticker boxes, 1 vehicle box, 2 eyedropper
        int selected = -1;
        bool dragging = false;
        ImVec2 dragStart{0, 0};
    } grab;
    bool showGrabber = false;
    bool loadReference(const std::string& path);
    void processGrabItem(GrabItem& it);
    std::string saveGrabItem(GrabItem& it);
    int placeGrabbed(const std::vector<int>& items, std::string& report);
    bool refToVehicleRay(glm::vec2 refPx, int side, bool flip, glm::vec3& origin, glm::vec3& dir, glm::vec3& up, float& unitsPerPx);
    void drawGrabber();
    std::string stickerPlacing;
    std::vector<std::pair<std::string, ImVec2>> pendingStickerDrops;
    bool stickerDrag = false;
    glm::vec3 dragOffset_{0.f};
    bool wheelUndo_ = false;
    // sticker gizmo (2D handles on the selected sticker): 0..3 corners (scale), 4..7 edges (width / height), 8 rotate
    int stickerHandle_ = -1, stickerHandleHover_ = -1;
    bool stickerBarHover_ = false;
    ImVec2 shCenter_{0, 0}, shStart_{0, 0};
    float shW0_ = 0, shH0_ = 0, shRot0_ = 0, shAng0_ = 0, shSign_ = 1;
    glm::vec2 shAxis_[2]{};          // screen directions of the sticker's u / v (unit, y down)
    void drawStickerGizmo(const ImVec2 q[4], const ImVec2& imgMin, const ImVec2& imgSize);
    int lastStickerPart_ = -1;
    std::vector<std::string> userStudios() const;

    // ---- panels (Panels.cpp)
    void drawBrowser();
    void drawProperties();
    void drawLibrary();
    void drawViewport();
    void drawStatusLog();
    void drawImportDialog();
    void drawRenderDialog();   // RenderDialog.cpp
    void drawAbout();              // ui/Suite.cpp
    void drawControl();
    c4dui::ControlUi& controlUi();
    bool showControl = false;      // the start choice: manual, Claude, open source model
    bool scripted = false;         // background mode, set before init()
    void drawMaterialEditor(Material& m, bool sceneMaterial);
    bool drawLayers(std::vector<MaterialLayer>& v);
    void setCondition(int id, float strength, bool floorToo);

    // ui state
    int workspace = 0;              // 0 STUDIO, 1 MATERIAL, 2 RENDER
    bool showBrowser = true, showProperties = true, showLibrary = true, showLog = false, showRender = false;
    bool showAbout = false, showImport = false, showGizmo = true, showLightFrames = true, showStats = true;
    bool showImGuiDemo = false;
    bool showSettings = false;
    UiSettings ui;
    void preFrame();                // applies theme, sizes and a loaded panel layout before ImGui::NewFrame
    void drawSettings();            // Settings.cpp
    c4dui::SettingsUi settingsUi;
    bool exportPreset(const std::string& path);
    bool importPreset(const std::string& path);
    void resetSettings();
    void resetLayout() { layoutBuilt_ = false; }
    std::string uiState() const;    // for --uiscript: what the interface did, as json
    bool holdSettings = false;      // --uishot: the settings file stays as it is
    // title bar, menus, ribbon, keys (Chrome.cpp)
    void buildTools();
    void handleShortcuts();
    void drawTop();
    void fileMenu();
    void viewMenu();
    std::string keyLabel(const std::string& id) const;
    std::string uiShotMenu;         // --uishot-menu: "file" or "view" is open in the picture
    bool showSearch = false;
    void openSceneDialog();
    void importDialog();
    void importPbrDialog();
    void hdriDialog();
    void stickerDialog();
    void leaveScene(std::function<void()> then);
    void newSceneAsk();
    std::string renderFolder() const;
    // borderless window (Window.cpp)
    bool maximized = false;
    void guardWindow();      // from now on the window stays on the screen, whoever sizes it
    void followScreen();     // each frame: a maximised window follows a change of the display
    void maximizeWindow(bool on);
    void beginWindowMove();
    void updateWindowResize();
    void toggleFullscreen();
    // local JSON-RPC API for the MCP server (Api.cpp)
    void startApi();
    void stopApi();
    void pumpApi();
    int apiClients() const;
    // MCP panel (ui/McpPanel.cpp): the API's recent calls, newest first (main thread only)
    struct ApiCall { std::string time, method, args, error; int ms = 0; bool ok = true; };
    std::deque<ApiCall> apiCalls;
    bool showMcp = true;
    void drawMcp();
    int gizmoOp = 0;                // 0 move, 1 rotate
    std::string importPath;
    ImportOptions importOpt;
    bool importReplace = true;
    std::string libraryFilter;
    float ballSize = 72.f;          // LIBRARY ball size (slider)
    // MATERIAL EDITOR window (double-click a ball)
    bool showMatEditor = false;
    Material editMat;
    std::string editSourceName;
    bool editSourceBuiltin = true;
    char saveAsName[128] = "";
    char studioNameBuf[128] = "";
    void openMaterialEditor(const Material& m);
    void drawMaterialEditorWindow();
    std::vector<MaterialLayer> copiedLayers_;
    void drawStudioPicker();
    int libraryCategory = 0;
    std::deque<LogLine> logLines;
    std::vector<std::string> recent;

    // viewport
    RenderTarget vpFull, vpFast;
    bool interacting = false;
    double lastInteract = 0;
    uint64_t generation = 1;
    int vpW = 0, vpH = 0;
    ImVec2 vpPos{0, 0}, vpSize{0, 0};
    int hoverId = -1;
    bool viewportHovered = false;
    float fps = 0;
    double sampleStart = 0, lastSampleTime = 0;
    int nextDenoiseAt = 8;
    bool paused = false;

    // import thread
    std::unique_ptr<ImportProgress> importProg;
    std::thread importThread;
    std::atomic<bool> importDone{false};
    bool importRunning = false;
    bool importReplaceRunning = true;
    std::string importError;
    Model importResult;

    // render dialog
    StillSettings still;
    VideoSettings video;
    BlenderSettings blenderSet;
    int renderTab = 0;
    int renderTabRequest = -1;      // one-shot tab switch
    bool renderFocusRequest = false;
    void openRender(int tab = -1) { showRender = true; renderFocusRequest = true; if (tab >= 0) { renderTab = tab; renderTabRequest = tab; } }
    int resPreset = 2;

private:
    void updateViewportRender();
    void handleViewportInput(const ImVec2& imgMin, const ImVec2& imgSize);
    void drawViewportOverlays(const ImVec2& imgMin, const ImVec2& imgSize);
    void drawViewCube(const ImVec2& corner);
    void drawNavBar(const ImVec2& centreBottom);
    void drawAxes(const ImVec2& corner);
    bool pickLight(const ImVec2& mouse, const ImVec2& imgMin, const ImVec2& imgSize, int& lightIndex);
    void finishImport();
    void updatePreviews();
    void saveSettings();
    void loadSettings();
    void addRecent(const std::string& p);
    StudioState capture() const;
    void restore(const StudioState& s);
    glm::mat4 viewMatrix() const;
    glm::mat4 projMatrix(float aspect) const;

    GLFWmonitor* windowMonitor() const;
    std::vector<c4dui::Command> commands_;
    std::vector<c4dui::Tool> tools_;
    std::function<void()> afterConfirm_;
    int savedChanges_ = 0;
    std::string pendingLayout_;
    int frontProperties_ = 0;
    bool openStudios_ = false, titleDrag_ = false, fullscreen_ = false, fullWasMax_ = false;
    float topH_ = 0;
    bool cubeDrag_ = false, cubeMoved_ = false, overOverlay_ = false;
    int cubeFace_ = -1;
    glm::vec3 cubeDir_{0.f};
    GLFWwindow* win_ = nullptr;
    bool quit_ = false, confirmClose_ = false;
    bool dirty_ = false;
    bool layoutBuilt_ = false;
    std::vector<StudioState> undo_, redo_;
    bool gizmoWasUsing_ = false;
    bool dragOrbit_ = false, dragPan_ = false;
    ImVec2 pressPos_{0, 0};
    int previewCursor_ = 0;
    int editPreviewSize_ = 0;
    int restoreRect_[4] = {100, 100, 1600, 960};
    int resizeEdges_ = 0, resizeStart_[2] = {0, 0}, resizeRect_[4] = {0, 0, 0, 0};
    bool resizing_ = false;
    struct ApiState;
    std::shared_ptr<ApiState> api_;
    std::string pendingOpen_;
};

nlohmann::json uiToJson(const UiSettings& u);
void uiFromJson(const nlohmann::json& j, UiSettings& u);
std::string openFileDialog(const char* filter, const std::string& title, const std::string& initialDir = "");
std::string saveFileDialog(const char* filter, const std::string& defName, const std::string& defExt);
std::string pickFolderDialog(const std::string& title);
void openInExplorer(const std::string& path);

} // namespace cr
