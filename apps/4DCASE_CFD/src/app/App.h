// 4D CASE CFD - the application: one wind-tunnel case, its run and its results
#pragma once
#include "../case/CaseIO.h"
#include "../engine/Pipeline.h"
#include "../post/Results.h"
#include "../render/Renderer.h"
#include "Settings.h"
#include "Api.h"
#include "../ui3d/C4dSuite.h"
#include <nlohmann/json.hpp>
#include <imgui.h>
#include <deque>
#include <map>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <memory>
#include <string>
#include <vector>

struct HWND__;

enum class Workspace { Setup = 0, Mesh, Solve, Results };
enum class SelKind { None, Case, Domain, Patch, Part, Region, Box, Reference, Solver, Surface };
enum class Tool { Select, Move, Rotate };
// how the vehicle is drawn: the smooth imported geometry, or the snappyHexMesh surface mesh (faces + edges, or edges only)
enum class GeoDisplay { Smooth = 0, Mesh, Wire, Domain };   // Domain: the computational cells on the centre plane and the ground
const char* geoDisplayName(GeoDisplay d);

struct Selection {
    SelKind kind = SelKind::None;
    int index = -1;     // part / box / patch / surface index
    int sub = -1;       // region
    bool operator==(const Selection& o) const { return kind == o.kind && index == o.index && sub == o.sub; }
};

struct LogLine { std::string time, text; int level = 0; };  // 0 info, 1 warn, 2 error

struct SurfaceView {
    std::string name;    // vehicle, planeY, planeZ, planeX, isoQ
    std::string label;
    bool visible = true;
    std::string field;   // display field: Cp, |U|, Ux, p, Q
    float lo = 0, hi = 1;
    bool autoRange = true;
    ColorMap cmap = ColorMap::Jet;   // each result surface has its own colour map (double-click its legend)
    int bands = -1;                  // -1: use the global setting
    float opacity = 1;               // 0.6.2: below 1 the surface is see-through (its front layer only)
    GpuMesh gpu;
    bool dirty = true;
};

struct DiagItem {
    std::string name;
    int status = 0;        // 0 ok, 1 note, 2 missing, 3 optional, 4 testing
    std::string detail, link, linkLabel, cmd;
    bool required = false; // blocks running cases when missing
    std::string hint;      // why it matters / how to fix (tooltip)
};

struct MeshInfo {
    bool valid = false, meshOk = false;
    std::string runDir, checkLog;
    long cells = 0, faces = 0, points = 0, hex = 0, prisms = 0, wedges = 0, pyramids = 0, tetWedges = 0, tets = 0, polys = 0;
    double maxNonOrtho = 0, avgNonOrtho = 0, maxSkew = 0, maxAspect = 0, minVol = 0, maxVol = 0, snappySeconds = 0;
    long severeNonOrtho = 0, highSkew = 0;
    int failedChecks = 0;
    std::vector<std::pair<int, long>> levels;   // snappyHexMesh cells per refinement level
    void parse(const std::string& runDir);
};

class App {
public:
    bool init(HWND__* hwnd, std::string& err);
    void shutdown();
    void beforeFrame();                   // between two frames: style, panel layout (AppChrome.cpp)
    void frame();                         // build UI + render; called every frame
    bool wantsClose() const { return quit_; }
    void requestClose() { askQuit_ = true; }
    bool titleBarHit(float x, float y) const;  // for WM_NCHITTEST (drag area of the custom title bar)
    void onDropFiles(const std::vector<std::string>& files);
    // headless screenshot support
    bool saveViewportPng(const std::string& path);
    std::string shotPath;   // when set, the app saves a screenshot after a few frames and quits
    bool offscreen = false; // --offscreen WxH: no window on screen; the API "snap" saves frames (films without the screen)
    int apiPort = 47420;    // --api-port N (an offscreen film copy beside the person's own app)
    // the path once the frame after the "snap" call has been drawn (one frame later: every panel has its new size)
    std::string snapPath() { return snapReq_ && snapWait_++ >= 1 ? snapPath_ : std::string(); }
    int snapQuality() const { return snapQuality_; }
    void snapDone(bool ok);
    int shotFrames = 0;
    bool idleForShot() const { return !surfLoading_ && pendingSurfaceTime_.empty(); }
    std::string startCase;  // command line: "sample", a case dir or .cfdcase
    Workspace startWs = Workspace::Setup;
    void log(const std::string& s, int level = 0);
    void execCommand(const std::string& line);
    std::string commandFault_;                    // why the last command was not done, "" when it was
    bool busy() const { return (pipeline_ && pipeline_->running()) || surfLoading_ || !pendingSurfaceTime_.empty() || resampling_ || streaming_ || diagTesting_ || domainJobOn_ || !uiSteps_.empty(); }
    std::vector<std::string> startCommands;
    void runStartCommands() { for (auto& c : startCommands) execCommand(c); }
    int stressFrames = 0;             // > 0: scripted UI stress test (headless)
    std::string stressGeometry;       // a geometry file to import during the stress test
    std::string stressResults;        // a run folder to open during the stress test
    void stressStep();
    double frameMsSum = 0, frameMsMax = 0; int frameCount = 0; size_t peakMem = 0, startMem = 0;

private:
    // ---- actions
    void loadSample(BenchId id);
    bool openFoamCaseDir(const std::string& dir, BenchId bench);
    bool openCaseFile(const std::string& path);
    bool saveCase(bool saveAs);
    void newCase();
    void importGeometryDialog();
    void importGeometry(const std::string& path, float unitScale);
    void runCase(int fromStep, bool checked = false);   // checked: the pre-run check was done or skipped
    void resumeRun();           // go on from the step that stopped
    void runLesFromResults();   // transient LES (pisoFoam) started from the converged RANS run that is open (runDir_)
    bool mayWriteRun(const std::string& dir);
    bool cloneRunForLes(const std::string& dst);   // a new case folder for the LES: set-up, mesh and the converged RANS time
    bool instant_ = false;
    bool planeHandle_ = true;   // 0.5.18: "handle off" hides the plane drag handle (films)      // LES results: colour by this time step's U / p instead of their running mean
    // pre-run check (AppPreflight.cpp): free memory and other OpenFOAM jobs; a run can wait in a queue
    bool preflight(int fromStep, bool interactive);
    void queueTick();
    void drawPreflight();
    bool showPreflight_ = false, preflightInteractive_ = true;
    int preflightFrom_ = 0, preflightOthers_ = 0, queuedRun_ = -1;
    double preflightNeed_ = 0, preflightHave_ = 0, queueCheckedAt_ = 0;
    std::string preflightNames_;
    // 4D CASE HUB: this app's queued / running run as %PUBLIC%\4DCASE_CFD\queue\<id>.json
    void writeQueueJob(const std::string& state);
    std::string queueJobId_;
    bool queueJobRunning_ = false;
    void requestRun();          // benchmarks: ask CPU or GPU first, other cases run at once
    void drawRunChoice();
    bool runChoice_ = false;
    void deviceCombo();         // CPU / GPU selector with the GPU state
    void stopRun();
    void openResultsDir(const std::string& dir);
    void computeFrontalArea();
    void fitBoxesToVehicle();
    void dropToGround(int part);
    void centerInTunnel(int part);
    void exportCoefficientsCsv();
    void openInParaView();
    void openFolder(const std::string& dir);
    void markDirty() { model_.dirty = true; geomDirty_ = true; }

    // ---- the frame around the panels, as in 4D CASE (AppChrome.cpp, ui3d/C4dUi)
    void buildTools();                    // commands_ and tools_ for this frame: menus, ribbon, toolbox, keys
    void drawTitleBar();
    void drawToolbar();
    void fileMenu();
    void viewMenu();
    void drawSettingsWindow();
    void initSettingsUi();
    void generalPage();
    void panelsPage();
    c4dui::ControlUi& controlUi();        // AppSuite.cpp: who controls the app
    void drawControlWindow();
    void controlPage();
    void presetsPage();
    // off-screen copies only: mouse and keys from the command "ui" (tests, films), one step per frame
    struct UiStep { int kind; float x, y; std::string text; };   // 0 move, 1 button, 2 key down, 3 key up, 4 text, 5 wheel, 6 wait
    std::deque<UiStep> uiSteps_;
    bool uiCommand(const std::vector<std::string>& w);
    bool exportPreset(const std::string& path);
    bool importPreset(const std::string& path);
    void drawNewCaseDialog();
    void askNewCase();                    // asks first when the open case has unsaved changes
    void openCaseDialog();
    void openFoamCaseDialog();
    void openResultsDialog();
    void saveImageDialog();
    void resetLayout();
    void toggleFullscreen();
    void homeView() { cam_.setView(-50, 22); fitView(); }
    void cycleGeoDisplay();
    std::vector<c4dui::Command> commands_;
    std::vector<c4dui::Tool> tools_;
    c4dui::SettingsUi settingsUi_;
    bool searchOpen_ = false, askNew_ = false, settingsSaveDue_ = false, settingsSized_ = false;
    int savedChanges_ = 0;
    double savedAt_ = 0;
    std::string pendingLayout_;           // layout.ini of a preset
    // undo / redo of the case settings: a copy of the model per step (the meshes are shared, not copied)
    void undoTick(bool now = false);
    void undoClear();                     // another case was opened
    void undoStep(bool redo);
    std::vector<CaseModel> undo_, redo_;
    CaseModel undoCur_;
    std::string undoJson_;                // undoCur_ as text; empty: take the open case as the new start
    double undoAt_ = 0;

    // ---- UI pieces (AppPanels.cpp)
    void drawBrowser();
    void drawProperties();
    void drawRunPanel();
    void drawCoeffPanel();
    void drawTimePanel();
    // local API (127.0.0.1:47420) + MCP panel (AppMcp.cpp)
    void startApi();
    void apiPump();
    nlohmann::json apiStatus();
    void drawMcpPanel();
    void probeOtherApps();
    struct OtherApp { std::string title, exe; int port = 0; bool running = false, apiUp = false; };
    ApiServer api_;
    bool showMcp_ = true, mcpFocus_ = false;
    double mcpReadAt_ = -100, appsProbedAt_ = -100;
    std::string mcpClients_;
    std::vector<std::string> mcpCalls_;
    std::vector<OtherApp> otherApps_;
    std::future<std::vector<OtherApp>> appsProbe_;
    void playbackTick();
    void drawLogPanel();
    void drawMeshPanel();
    void loadMeshView();
    void drawMeshInScene();
    bool ensureMeshView();                  // loads the snappyHexMesh view of the open run; true when the surface mesh is there
    void drawMeshGeometry(bool overCp);     // vehicle as its snappyHexMesh surface mesh (geoDisplay_)
    void setGeoDisplay(GeoDisplay d, bool quiet = false);
    void drawDisplaySwitch(ImVec2 o, ImVec2 size, float x, float y, float h);
    void drawDomainMesh();                  // DOMAIN: cells of the centre plane and the ground around the smooth vehicle
    V3 geoSurfaceColor(V3 def) const { return settings_.geoSurfaceSet ? V3(settings_.geoSurface[0], settings_.geoSurface[1], settings_.geoSurface[2]) : def; }
    void geoLineTint(float alphaScale = 1.f) { if (settings_.geoLineSet) renderer_.setLineTint(settings_.geoLine[0], settings_.geoLine[1], settings_.geoLine[2], settings_.geoLine[3] * alphaScale); }
    void drawPalettePopup(ImVec2 anchor);
    void geometryColours();                  // surface and mesh lines (palette pop-up, SETTINGS > Appearance)
    void applyBackground();                  // the background of c4dui::look() -> renderer_ (every frame)
    bool backgroundCommand(const std::vector<std::string>& w);   // "background default | r g b | r g b r2 g2 b2 | #hex [#hex]"
    void saveViewSettings() { if (shotPath.empty() && !offscreen && stressFrames <= 0) settings_.save(); }   // the person's copy only   // surface and mesh line colours (palette button by the display switch)
    std::shared_ptr<ApiServer::Request> snapReq_;
    std::string snapPath_;
    int snapQuality_ = 95;
    int snapWait_ = 0;                       // frames drawn since the snap was asked (two: every panel has its new size)
    int paletteReq_ = 0;                     // command "palette": opens the pop-up after 30 frames (screenshots)
    void startDomainJob();                  // older runs: cut the ground patch mesh with postProcess (system/meshDomain)
    void finishDomainJob();
    bool domainAvailable() const { return meshSliceGpu_.vao != 0; }
    // DOMAIN on screen: the domain cells take the result planes' place (no plane legend or plane handle either)
    bool domainShown() const { return geoDisplay_ == GeoDisplay::Domain && domainAvailable() && meshSurfGpu_.vao != 0; }
    // RESULTS: time playback and movable cut planes (AppPlane.cpp)
    double& planePos(int axis);
    std::vector<std::string> fieldTimes() const;   // cached for 1 s (called every frame)
    mutable std::vector<std::string> fieldTimesCache_;
    mutable double fieldTimesAt_ = -1;
    mutable std::string fieldTimesDir_;
    void resamplePlane(const std::string& name, const std::vector<std::string>& times);
    std::string nearestFieldTime(const std::string& t) const;
    std::string planeFunc(const std::string& name) const;
    void applyMovedPlanes();
    void movePlaneTo(const std::string& name, double pos);
    void resetPostState();
    std::map<std::string, double> movedPlanes_;     // cut planes the user moved: name -> position (kept for every time step)
    std::map<std::string, Surface> movedSurf_;      // last cut of each moved plane
    std::map<std::string, std::string> movedKey_;   // which file is shown for it
    // STREAMLINES (AppStream.cpp): OpenFOAM streamLine through postProcess, seeds from a line or a grid
    void drawStreamPanel();
    void drawStreamSeeds(ImVec2 origin, ImVec2 size);
    void drawStreamInScene();
    void streamSeeds(std::vector<V3>& out) const;
    std::string streamFunc() const;
    static std::string streamFuncFor(const std::vector<V3>& seeds, int dir, int type);
    // sweep (video / study): one rake moved step by step; all steps traced in one OpenFOAM job, then shown one by one
    struct StreamSweep { bool on = false; float x = 0, z0 = 0, z1 = 0, y0 = 0, y1 = 0; int count = 0, n = 20; } sweep_;
    void sweepSeeds(int k, std::vector<V3>& out) const;
    void computeStreamSweep(const std::string& fieldTime);
    void showSweepStep(int k);
    void computeStreamlines(const std::string& fieldTime);
    void finishStream();
    void uploadStream();
    void defaultStreamSeeds();
    bool showStream_ = false, streamVisible_ = true, streamFollow_ = true, streamInit_ = false, streamAuto_ = true;
    std::string focusPanel_;   // "panel" command: open this docked panel and bring it to the front
    int focusFrames_ = 0;      // a panel that was closed exists only after its next draw: focus for a few frames
    int streamSeedType_ = 0, streamN_ = 20, streamNy_ = 6, streamNz_ = 6, streamDir_ = 0, streamField_ = 0;
    V3 streamA_, streamB_;                // line seeds: start, end
    V3 streamC_, streamFocus_;            // point-cloud seeds: centre (upstream) and the picked point it aims at
    float streamR_ = 0.03f;               // point-cloud radius
    bool streamPicking_ = false, streamHasFocus_ = false;
    int streamMode_ = 0;                  // 0 lines, 1 arrows
    bool streamArrowLines_ = true;
    float streamArrowSize_ = 0.04f, streamArrowGap_ = 0.25f, streamArrowRadius_ = 0.015f;
    bool streamAutoApply_ = true;
    int streamDrag_ = -1;                 // seed gizmo: 0..2 move along x/y/z, 3 radius
    ImVec2 streamDragMouse_;
    V3 streamDragC_, streamDragA_, streamDragB_, streamDragGlo_, streamDragGhi_;
    float streamDragGx_ = 0, streamDragR_ = 0;
    void applyStream();
    void streamCentreRadius(V3& c, float& r, V3& rdir) const;
    std::vector<LineVert> streamArrows_;  // cone triangles for the arrow mode
    float streamGx_ = 0;                  // grid seeds: x position
    V3 streamGlo_, streamGhi_;            // grid seeds: y / z range (x unused)
    ColorMap streamCmap_ = ColorMap::Jet;
    float streamWidth_ = 2.f, streamLo_ = 0, streamHi_ = 1;
    Surface streamData_;
    GpuLines streamGpu_;
    std::string streamTime_, streamShown_;
    bool streaming_ = false;
    ToolJob streamJob_;
    std::string streamJobTime_, streamJobFunc_, streamAppliedFunc_, streamFailKey_;
    void finishResample();
    void drawPlaneGizmo(ImVec2 origin, ImVec2 size);
    void drawPresetDialog();
    void drawParallelPanel();
    bool showParallel_ = false;
    int parallelPreset_ = 0;
    void runDiagnostics();
    void drawDiagnostics();
    std::vector<DiagItem> diag_;
    bool showDiag_ = true;
    struct FilmSave { bool on=false; std::vector<bool> views; bool cp=true, tunnel, bc, boxes, grid, labels, axes, status, run, coeffs, time, logp, resid, mcp, stream; } film_;
    std::atomic<bool> diagTesting_{false};
    int diagTestIndex_ = -1, diagTestStatus_ = 0;
    std::string diagTestMsg_;
    std::mutex diagMx_;
    std::unique_ptr<std::thread> diagThread_;
    double diagRanAt_ = 0;
    bool diagOpenGuide_ = false;
    int presetView_ = -1;            // surface whose colour map is being edited
    int presetPick_ = -1;
    char presetSearch_[64] = "";
    void drawResidualPanel();
    void drawResultsPanel();
    void drawStatusPanel();
    void drawStartWindow();
    void drawImportDialog();
    void drawAboutWindow();
    void drawQuitDialog();
    void drawOpenFault();
    std::string openFault_;          // why the last case file could not be opened, shown until OK
    void drawSetupSections();
    void propsPart(Part& p, int index);
    void propsBox(RefBox& b, int index);
    void propsDomain();
    void propsPatch(int index);
    void propsReference();
    void propsSolver();
    void propsMesh();
    void benchmarkCard();
    void coefficientTable();
    void keyResults();
    void plotSeries(const char* id, const std::vector<std::pair<std::string, std::vector<float>>>& series,
                    const std::vector<float>& x, bool logY, float height, const std::vector<ImU32>& colors);

    // ---- viewport (AppViewport.cpp)
    void drawViewport();
    void renderScene(int w, int h);
    void sceneLines(std::vector<LineVert>& lines, std::vector<LineVert>& faces);
    void viewportInput(ImVec2 origin, ImVec2 size);
    void drawViewCube(ImVec2 origin, ImVec2 size);
    void drawNavBar(ImVec2 origin, ImVec2 size);
    void drawGizmo(ImVec2 origin, ImVec2 size);
    void drawLegend(ImVec2 origin, ImVec2 size);
    void drawLabels(ImVec2 origin, ImVec2 size);
    void fitView();
    bool pick(float nx, float ny, Selection& out, V3* hit = nullptr);
    void syncGpu();
    void syncResultSurfaces();
    void surfaceScalars(const Surface& s, const std::string& field, std::vector<float>& out) const;

    HWND__* hwnd_ = nullptr;
    Settings settings_;
    CaseModel model_;
    ImportReport importRep_;
    Engine engine_;
    std::unique_ptr<Pipeline> pipeline_;
    CaseResults results_;
    std::string runDir_;
    std::string nextCaseDir_;   // "casedir <dir>": the next new run is written exactly here (case by case, project by project)
    Renderer renderer_;
    Camera cam_;
    std::vector<GpuMesh> partGpu_;
    std::vector<SurfaceView> surfViews_;
    bool geomDirty_ = true;
    Workspace ws_ = Workspace::Setup;
    Selection sel_;
    Tool tool_ = Tool::Select;
    std::deque<LogLine> log_;
    bool logErrorsOnly_ = false;
    std::string cmdBuf_;

    // view toggles
    bool showTunnel_ = true, showBC_ = true, showBoxes_ = true, showLabels_ = true, showAxes_ = true;
    bool& showGrid_ = c4dui::look().showGrid;
    bool showGeometry_ = true, showResults_ = true, showCpOnVehicle_ = true;
    ColorMap cmap_ = ColorMap::CoolWarm;
    int bands_ = 0;

    // windows
    bool showStart_ = true, showControl_ = false, showSettings_ = false, showAbout_ = false, showImport_ = false, askQuit_ = false, quit_ = false;
    bool showStatus_ = true, showRun_ = true, showCoeffs_ = true, showTime_ = true, showLog_ = true, showResiduals_ = true;
    std::vector<std::string> logLines_;
    // replay N: a finished run's RESIDUALS, FORCE COEFFICIENTS and OPENFOAM LOG as they stood at iteration N (films)
    int replayIter_ = 0, replayShown_ = -1;
    std::string replayDir_;
    std::vector<std::string> replayLines_;
    std::vector<size_t> replayEnd_;      // replayEnd_[k]: lines up to the end of iteration k (index 0: the header)
    Residuals replayRes_;
    void loadReplay();
    size_t logCursor_ = 0;
    const Pipeline* logPipe_ = nullptr;
    int logStep_ = -1;           // -1 live, else a step's log file
    bool logFollow_ = true;
    std::string logFilter_;
    std::string importPath_;
    int importUnits_ = 0;  // 0 m, 1 mm, 2 cm, 3 in
    // viewport state
    ImVec2 vpOrigin_{0, 0}, vpSize_{0, 0};
    unsigned vpTex_ = 0;
    bool vpHovered_ = false;
    int dragMode_ = 0;      // 0 none, 1 orbit, 2 pan, 3 gizmo, 4 view cube
    int gizmoAxis_ = -1;
    bool gizmoRotate_ = false;
    V3 gizmoStartT_, gizmoStartR_;
    ImVec2 gizmoStartMouse_;
    float titleH_ = 34, titleDragX0_ = 0, titleDragX1_ = 0;
    double lastResultsPoll_ = 0;
    int frameNo_ = 0;
    bool firstLayout_ = true;
    std::string lastError_;
    std::future<bool> surfLoad_;
    std::shared_ptr<CaseResults> surfTmp_;
    bool surfLoading_ = false;
    std::string pendingSurfaceTime_;
    std::string loadingTime_;
    std::string newestShown_;      // the time step that was the newest when it was loaded: from there the view follows the run
    bool loadingNewest_ = false;
    CoeffSummary summary_;
    bool layoutReset_ = false;
    bool statusPlaced_ = false;
    bool benchPick_ = false;
    float zoomAfterFit_ = 0;
    bool cameraSet_ = false;
    bool resampling_ = false;
    ToolJob resampleJob_;
    std::string resampleName_, resampleTime_;
    std::string postProcessCmd(const std::string& args, std::string& err);   // serial or parallel, matching the run
    bool planeDrag_ = false;
    float planeDragPos_ = 0, planeDragStart_ = 0;
    ImVec2 planeDragMouse_;
    int planeDragView_ = -1, skipPickFrame_ = -1;
    bool playing_ = false, playLoop_ = true;
    float playFps_ = 4;
    double lastFrameTime_ = 0;
    bool showMeshPanel_ = true, showMeshSlice_ = false, meshViewLoaded_ = false;
    GeoDisplay geoDisplay_ = GeoDisplay::Smooth;
    std::string meshViewDir_;
    double meshViewTried_ = -100;
    MeshInfo meshInfo_;
    double meshInfoTime_ = 0;
    Surface meshSlice_, meshSurf_;
    GpuMesh meshSliceGpu_, meshSurfGpu_;
    GpuLines meshSliceLines_, meshSurfLines_, meshSurfWire_, meshSurfCp_;
    Surface meshFloor_;
    GpuMesh meshFloorGpu_;
    GpuLines meshFloorLines_, meshSliceDomLines_;
    ToolJob domainJob_;
    bool domainJobOn_ = false;
    std::string domainJobDir_;
};
