# 4D CASE CFD rules

4D CASE CFD turns 3D CAD geometry into OpenFOAM cases for academic research. It is not a black box: every case it
writes is a plain OpenFOAM case that can be read file by file, run again by hand, and checked in other tools.

## Why it exists

To prove impact and contribution and to pass peer review. The most important goals are:

- benchmark validation before any new result
- correct boundary conditions
- academic value

## Keep every result

1. Always keep results folder by folder, case by case and project by project. Nothing is overwritten or purged:
   every written time stays (purgeWrite 0).
2. One case per folder. A transient LES or DDES started from a RANS result is a new case folder, cloned from the RANS
   case (`lesrun <new case dir>`). The RANS case stays as it was.
3. Every parameter is traceable. Each case folder holds:
   - `system\`, `constant\` and `0.orig\`, the case as OpenFOAM reads it
   - `logs\`, the log of every step
   - `README.txt`, every parameter with its value, formula and source
   - `4dcase_cfd.json`, the 4D CASE CFD settings
   - `Allrun`, the same steps for OpenFOAM on Linux
   - for a case started from another case, the source case and time on the first lines of `README.txt`
4. Every case can be verified outside 4D CASE CFD:
   - ParaView on Linux or Windows: open `case.foam`.
   - Tecplot 360 on Windows: File > Load Data > OpenFOAM Data.
   - The fields are reconstructed after the run, so the processor folders are not needed to read them.
5. A published benchmark runs as its authors set it up (their own dictionaries), and its reference values and source
   are written next to the result.

## The surface is the CAD surface

- The vehicle surface given to the mesher is the modeller's own tessellation of the CAD (B-rep), exported per part.
  No vertex clustering, decimation or smoothing on the way; only identical vertices are welded.
- Only snappyHexMesh changes the surface, by its refinement level. Anything coarser than the CAD shows up as pits
  and notches on rims and seams, and it goes straight into the mesh.
- Check before meshing: render the surface in SMOOTH display close up (wheel arches, rims, seams) next to the
  modeller's view, and keep those renderings with the case.

## Boundary conditions written by 4D CASE CFD

| Patch | U | p | k, omega, nuTilda | nut |
|---|---|---|---|---|
| inlet | fixedValue (U 0 0) | zeroGradient | fixedValue from I and l | calculated |
| outlet | inletOutlet | fixedValue 0 | inletOutlet | calculated |
| lowerWall, rolling road | fixedValue (U 0 0) | zeroGradient | wall functions | nutUSpaldingWallFunction |
| upperWall, front, back | slip | zeroGradient | zeroGradient | calculated |
| vehicle | noSlip | zeroGradient | kqRWallFunction, omegaWallFunction, nuTilda 0 | nutUSpaldingWallFunction |
| wheels | rotatingWallVelocity, omega = U / R about the axle | as vehicle | as vehicle | as vehicle |

Inlet turbulence from the intensity I and length scale l:

- k = 1.5 (U I)^2
- omega = sqrt(k) / (Cmu^0.25 l), with Cmu = 0.09
- nuTilda = 3 nu (Spalart and Rumsey 2007)

A Spalart-Allmaras DDES starts from the converged RANS fields, with nuTilda = nut of the RANS (internal values; boundary
conditions as in 0.orig).
