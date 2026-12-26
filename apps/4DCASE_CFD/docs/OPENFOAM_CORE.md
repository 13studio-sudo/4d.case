# The OpenFOAM core of 4D CASE CFD

Every case 4D CASE CFD runs is a plain OpenFOAM case (OpenFOAM v2306 or later, openfoam.com syntax). This page maps
each file of a case to the function that writes it, so the case can be checked line by line against the source.
All case files are written by `src/case/CaseIO.cpp`; the steps are run by `src/engine/Pipeline.cpp`.

## Case folder

| File | Written by (CaseIO.cpp) | Content |
|---|---|---|
| `system/blockMeshDict` | `blockMeshDict()` | the wind tunnel: one hex block, the six patches of `patchDefs()` |
| `system/snappyHexMeshDict` | `snappyDict()` | surfaces and their levels, refinement boxes, feature edges, layers, mesh quality |
| `system/surfaceFeatureExtractDict` | `featureDict()` | feature edges of each part (included angle 150) |
| `system/decomposeParDict` | `decomposeDict()` | scotch, hierarchical or simple, one subdomain per process |
| `system/controlDict` | `controlDictSteady()` | simpleFoam, iterations, write every `steadyWriteEvery()`, purgeWrite 0 |
| `system/fvSchemes` | `fvSchemesSteady()` | steady schemes (below) |
| `system/fvSolution` | `fvSolutionSteady()` | GAMG for p, smoothSolver for U and the turbulence fields, SIMPLEC |
| `system/functions` | `functionsFile(m, false)` | forceCoeffs, forces, per-region forces, Q, yPlus, sampled surfaces |
| `system/functionsLES` | `functionsFile(m, true)` | the same for the LES, plus vorticity and fieldAverage |
| `system/meshSlices` | `meshSlicesFile()` | the mesh view after snappyHexMesh (centre plane, floor, vehicle) |
| `constant/turbulenceProperties` | `turbulenceRas()` | RAS model (kOmegaSST by default) |
| `constant/transportProperties` | `writeFoamCase()` | Newtonian, nu |
| `constant/triSurface/<part>.obj` | `writeFoamCase()` | each vehicle part, one patch per group |
| `0.orig/U, p, k, omega, nut, nuTilda` | `fieldFile()` and `bc()` | initial values and boundary conditions (below) |
| `lesFiles/` | `controlDictLes()`, `fvSchemesLes()`, `fvSolutionLes()`, `turbulenceLes()` | the LES stage, copied into place by `writeLesStage()` |
| `Allrun` | `writeFoamCase()` | the same steps as OpenFOAM commands, for Linux |
| `README.txt` | `writeCaseReadme()` in `src/app/App.cpp` | every parameter with its value, formula and source |
| `4dcase_cfd.json` | `CaseModel::toJson()` | the 4D CASE CFD settings of the case |
| `case.foam` | `writeFoamCase()` | empty file for ParaView and Tecplot |

A published benchmark is written by `writeReplicaCase()` instead: its own dictionaries, with only the run controls,
the forces and the sampling set.

## Steps (Pipeline.cpp)

| Step | OpenFOAM | Note |
|---|---|---|
| features | `surfaceFeatureExtract` | when feature refinement is on |
| blockMesh | `blockMesh` | |
| decompose | `decomposePar -force` | more than one process |
| snappy | `snappyHexMesh -overwrite` | parallel |
| restore0 | copy `0.orig` to `0` | |
| checkMesh | `checkMesh` | parallel |
| meshView | `postProcess -dict system/meshSlices -time 0` | |
| potential | `potentialFoam` | initial field |
| simple | `simpleFoam` | steady RANS |
| lesPrep | `writeLesStage()` | the last RANS time becomes t = 0; for SA DDES nuTilda = RANS nut |
| piso | `pisoFoam` | transient LES or DDES |
| reconstructMesh, reconstruct | `reconstructParMesh -constant`, `reconstructPar` | fields readable without the processor folders |

## Boundary conditions (`patchDefs()`, `bc()`, `fieldFile()`)

| Patch | U | p | k | omega | nuTilda | nut |
|---|---|---|---|---|---|---|
| inlet | fixedValue (U 0 0) | zeroGradient | fixedValue k | fixedValue omega | fixedValue 3 nu | calculated |
| outlet | inletOutlet (0 0 0) | fixedValue 0 | inletOutlet | inletOutlet | inletOutlet | calculated |
| lowerWall, moving | fixedValue (U 0 0) | zeroGradient | kqRWallFunction | omegaWallFunction | fixedValue 0 | nutUSpaldingWallFunction |
| upperWall, front, back, slip | slip | zeroGradient | zeroGradient | zeroGradient | zeroGradient | calculated |
| vehicle parts | noSlip | zeroGradient | kqRWallFunction | omegaWallFunction | fixedValue 0 | nutUSpaldingWallFunction |
| rotating regions | rotatingWallVelocity | as vehicle | as vehicle | as vehicle | as vehicle | as vehicle |

Inlet turbulence (`FlowModel` in `src/case/CaseModel.h`): k = 1.5 (U I)^2, omega = sqrt(k) / (Cmu^0.25 l) with
Cmu = 0.09, nuTilda = 3 nu. A wheel of radius R rolling on the ground at speed U: origin on the axle, axis (0 -1 0),
omega = U / R.

## Schemes and solvers

| | Steady RANS | LES / DDES |
|---|---|---|
| time | steadyState | backward |
| div(phi,U) | bounded Gauss linearUpwindV grad(U) | Gauss LUST grad(U) |
| turbulence | bounded Gauss upwind | Gauss limitedLinear 1 |
| grad | Gauss linear, grad(U) cellLimited Gauss linear 1 | Gauss linear |
| laplacian, snGrad | Gauss linear limited corrected 0.33 | Gauss linear limited corrected 0.33 |
| p | GAMG, tolerance 1e-7, relTol 0.05 | GAMG 1e-6, relTol 0.05, pFinal relTol 0 |
| algorithm | SIMPLE consistent (SIMPLEC), U 0.9, others 0.7 | PISO, 2 correctors, 1 non-orthogonal |
| model | kOmegaSST | Smagorinsky with van Driest, WALE, or SpalartAllmarasDDES (delta cubeRootVol) |

## Forces

`forceCoeffs` on the vehicle patches: rhoInf, magUInf = U, lRef, Aref (the frontal area projected on the y-z plane
when "auto" is on), CofR, lift (0 0 1), drag (1 0 0), pitch axis (0 1 0). Coefficients are written every step to
`postProcessing/forceCoeffs/<start>/coefficient.dat`.
