// 4D CASE CFD - import an existing OpenFOAM case, export a runnable OpenFOAM (v2306+ / ESI) case
#pragma once
#include "CaseModel.h"
#include <string>
#include <vector>

struct ImportReport {
    std::vector<std::string> notes;     // things the user should know (mismatches, assumptions)
    std::string caseDir;                // directory with system/blockMeshDict
    std::string lesDir;                 // lesFiles dir (if the case is a RANS->LES tutorial layout)
};

// Load an OpenFOAM case directory (or the parent of a motorBike-tutorial style case). Fills model, reads geometry.
bool importFoamCase(const std::string& dir, CaseModel& model, ImportReport& rep, std::string& err);

// Load the geometry file of every part (after fromJson). Missing files become errors in err.
// caseDir: when the model file of a part is gone, the same file is looked for in and around this folder (a project that
// was moved or copied as a whole); every part found that way gets its new path and a line in moved.
bool loadPartMeshes(CaseModel& model, std::string& err, const std::string& caseDir = {}, std::vector<std::string>* moved = nullptr);

// Add a geometry file as a new part, placed on the ground in front of the refinement zone if place==true.
bool addGeometry(CaseModel& model, const std::string& path, float unitScale, bool place, std::string& err);

// Write the OpenFOAM case into outDir. Returns false and err on failure.
struct WriteOptions {
    bool lesStage = false;   // write the LES control files (used when switching from RANS)
    int nProcs = 8;
};
bool writeFoamCase(const CaseModel& model, const std::string& outDir, const WriteOptions& opt, std::string& err);
// Switch an existing (decomposed) case to the LES stage: control/schemes/solution/turbulence + initial time.
bool writeLesStage(const CaseModel& model, const std::string& outDir, std::string& err);
// iterations between two written steady fields
int steadyWriteEvery(const CaseModel& model);
// GPU: pressure solver through petsc4Foam (CUDA matrices), appended to system/ and lesFiles/ fvSolution + controlDict
bool applyGpuSolver(const std::string& caseDir);

// Names of all patches that the force function objects use (regex for OpenFOAM)
std::string forcePatchRegex(const CaseModel& model);
