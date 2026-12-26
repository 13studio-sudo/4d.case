// 4D CASE CFD - the wind-tunnel case: geometry, domain, boundary conditions, mesh, solver, reference values
#pragma once
#include "../geom/TriMesh.h"
#include <memory>
#include <string>
#include <vector>

enum class SideBC { ZeroGradient = 0, Symmetry, Slip };          // top and sides
enum class GroundBC { ZeroGradient = 0, Moving, NoSlip, Slip };   // lower wall
enum class Tier { Quick = 0, Paper, Original, Custom };
enum class RasModel { kOmegaSST = 0, SpalartAllmaras, kEpsilon };
enum class LesModel { Smagorinsky = 0, WALE, SpalartAllmarasDDES };

const char* tierName(Tier t);
const char* sideBCName(SideBC b);
const char* groundBCName(GroundBC b);
const char* rasName(RasModel m);
const char* lesName(LesModel m);

// A rotating wall region, e.g. the wheels of one axle on a rolling road.
// OpenFOAM rotatingWallVelocity: U = -omega * ((r - origin) x axis/|axis|).
// A wheel of radius R rolling on a ground that moves at U along +x: origin on the axle, axis (0 -1 0), omega = U / R.
struct Rotation {
    std::string region;        // surface region of the part (patch <part>_<region>)
    V3 origin{0, 0, 0};        // a point on the axis (m)
    V3 axis{0, -1, 0};
    double omega = 0;          // rad/s
};

struct Part {
    std::string name;          // OpenFOAM geometry name (letters, digits, _)
    std::string sourcePath;    // original file
    std::string foamFile;      // file name the source case's snappyHexMeshDict expects (benchmark replicas)
    std::shared_ptr<TriMesh> mesh;
    V3 translate{0, 0, 0};
    V3 rotateDeg{0, 0, 0};     // applied X, then Y, then Z, about pivot
    V3 pivot{0, 0, 0};         // in source units
    float scale = 1.f;         // source units -> metres (0.001 for mm)
    bool visible = true;
    bool inForces = true;
    int levelMin = 7, levelMax = 8;
    std::vector<bool> regionVisible;
    std::vector<Rotation> rotations;   // rotating wall regions (wheels)
    M4 transform() const;      // source -> tunnel coordinates (metres)
};

struct RefBox {
    std::string name = "refinementBox";
    V3 lo{-1, -0.7f, 0}, hi{8, 0.7f, 2.5f};
    int level = 4;
    bool visible = true;
};

struct Domain {
    V3 lo{-12, -5, 0}, hi{23, 5, 15};   // paper: 35 x 10 x 15 m
    int nx = 35, ny = 10, nz = 15;       // background blockMesh cells
    GroundBC ground = GroundBC::ZeroGradient;
    SideBC top = SideBC::ZeroGradient;
    SideBC sides = SideBC::ZeroGradient;
    double baseCell() const { return (hi.x - lo.x) / nx; }
};

struct Flow {
    double U = 100;            // m/s along +x (the vehicle moves along -x)
    double nu = 1.5e-5;        // m^2/s
    double rho = 1.225;        // kg/m^3 (for forces in N)
    double intensity = 0.004;  // turbulence intensity at the inlet
    double lengthScale = 0.5;  // m
    double k() const { return 1.5 * (U * intensity) * (U * intensity); }
    double omega() const;
    double nuTilda() const { return 3 * nu; }
};

struct Reference {
    double Aref = 0.52;        // m^2 frontal area (paper)
    double lRef = 1.42;        // m wheelbase
    V3 CofR{0.72f, 0, 0};      // moment centre (axle midpoint on the ground)
    bool autoArea = false;     // compute Aref from the geometry
};

struct MeshSettings {
    int nCellsBetweenLevels = 3;
    bool layers = false;
    int nLayers = 3;
    double expansion = 1.2;
    double finalLayer = 0.4;   // relative
    bool groundLayers = false; // 0.6.4: boundary layers on the ground (lowerWall) as well, as in the motorBike tutorial
    double firstLayer = 0;     // 0.6.3: absolute first-layer thickness (m) for a resolved wall (y+ ~ 1); 0 = relative final layer
    int featureLevel = 0;      // 0 = no explicit feature edge refinement
    V3 locationInMesh{3, 3, 0.43f};
    double resolveFeatureAngle = 60;
    int nearLevel = 5;         // second box around the vehicle (0 = off)
    bool nearBox = true;
};

struct SolverSettings {
    RasModel ras = RasModel::kOmegaSST;
    int steadyIters = 800;
    bool runLes = false;
    LesModel les = LesModel::Smagorinsky;
    double dt = 1e-4;
    double endTime = 0.3;      // s of LES
    double avgStart = 0.1;     // average LES coefficients from here
    int nProcs = 8;
    // parallel plan (PARALLEL panel): decomposition and MPI launch
    int decompMethod = 0;      // 0 scotch, 1 hierarchical, 2 simple
    int decompN[3] = {2, 2, 2};// hierarchical / simple: subdomains in x y z (product = nProcs)
    std::string decompOrder = "xyz";
    std::string mpiArgs;       // extra mpiexec arguments (e.g. -affinity, -env ...)
    std::string hosts;         // cluster: "node1:8 node2:8" -> mpiexec -hosts
    bool normalPriority = false; // default: below normal so the PC stays responsive
    int writeEvery = 1000;     // LES steps between field writes
    bool upwind = false;       // paper: bounded Gauss upwind; default linearUpwind for accuracy
    int device = 0;            // 0 CPU, 1 GPU (pressure solver on the GPU through petsc4Foam; needs a GPU-enabled OpenFOAM)
};

struct PostSettings {
    double qIso = 20000;       // Q-criterion iso value (1/s^2)
    int frames = 20;           // result surfaces written this many times per run (time steps to play back)
    double cutY = 0;           // vertical centre plane
    double cutZ = 0.4;         // horizontal plane height
    double cutX = 1.0;         // cross plane
    bool reconstruct = true;   // after the run: reconstructPar (one serial case for ParaView / Tecplot)
    bool exportVtk = false;    // after the run: foamToVTK -legacy -latestTime (VTK files, large)
};

enum class BenchId { None = 0, RL9_10, TutorialSimple, TutorialLes };
const char* benchFolder(BenchId b);   // sample folder name
const char* benchTitle(BenchId b);

struct BenchmarkTarget {
    bool active = false;
    BenchId id = BenchId::None;
    std::string label = "Chien & Wang 2024, closed wing, LES 14.9M cells, 100 m/s";
    std::string source;        // where the reference numbers come from
    double Cd = 0.319, Cl = -0.086, Cm = 0;
    bool hasCm = false;
    double CdWingless = 0.272, ClWingless = 0.033;
    double tolerance = 0.10;   // pass band (relative) for Cd
    double clBand = 0.03;      // absolute pass band for Cl
    void setFor(BenchId b);
};

struct CaseModel {
    std::string name = "Untitled";
    std::string filePath;      // .cfdcase file (json)
    std::string sourceCase;    // imported OpenFOAM case directory, if any
    std::vector<Part> parts;
    std::vector<RefBox> boxes;
    Domain domain;
    Flow flow;
    Reference ref;
    MeshSettings mesh;
    SolverSettings solver;
    PostSettings post;
    BenchmarkTarget bench;
    Tier tier = Tier::Quick;
    // Benchmark replica: run the source case's own files (numerics, models, mesh settings), converted to v2606.
    // Active when the case was imported and the tier is "As in the case files".
    bool replica() const { return !sourceCase.empty() && tier == Tier::Original; }
    bool needFeatures = false;
    double caseU = 0;          // inlet speed written in the source case's 0/ files (replicas change it to flow.U) // the source case's snappyHexMeshDict uses feature edge files (.eMesh)
    bool dirty = false;

    Box3 geometryBounds() const;
    // Apply a preset of mesh refinement levels (Quick / Paper / Original)
    void applyTier(Tier t);
    void defaultBoxesAroundGeometry();
    // Rough estimates used in the UI
    double estimateCells() const;
    double estimateMemoryGB() const { return estimateCells() * 1.3e-6 + 0.5; }
    double minCellSize() const;
    double courant() const { return flow.U * solver.dt / std::max(1e-9, minCellSize()); }
    double estimateHours(bool les, int cores = -1) const;   // cores < 0: solver.nProcs
    std::string validate() const;  // empty if OK, otherwise a readable problem

    std::string toJson() const;
    bool fromJson(const std::string& text, std::string& err);
};

std::string sanitizeName(const std::string& s);
