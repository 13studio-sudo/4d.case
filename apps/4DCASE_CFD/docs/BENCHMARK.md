# Benchmark validation

4D CASE CFD has three benchmarks. Pick one in the start window, File > Benchmark Validation, or SETUP > CASE > Benchmark Validation.
Each one runs **the case files themselves**: mesh settings, boundary conditions, schemes, solver settings,
turbulence models, time step and reference values. They are converted only where the Windows OpenFOAM v2606 build needs it:

- `momentumTransport` (OpenFOAM 8) becomes `turbulenceProperties` (`model` -> `RASModel` / `LESModel`).
- Function objects are replaced by 4D CASE CFD's own: forces and coefficients, per-part forces, Q, y+, and sampled surfaces.
- Fields are written as ascii with 10 digits. snappyHexMesh in this build refuses 6-digit ascii because it is coarser than
  its 1e-6 merge tolerance.
- Decomposition uses scotch on the CPU cores you choose.

The MESH tab's Quick / Paper presets turn a benchmark into a regular 4D CASE CFD case with coarser or finer meshes.
That's useful for a fast check, but it is not the benchmark.

## 1. LES_RL9-10_v100ms (default): the paper case

Chien H., Wang C.-C. (2024). *Numerical study of motorbike aerodynamic wing kit.* J. Mechanics 40:313-324, doi:10.1093/jom/ufae025.

| | Case files | Paper |
|---|---|---|
| Domain, inlet | 35 x 10 x 15 m, 100 m/s | same |
| Mesh | blockMesh 1 m, surface level 9-10, box level 5 | grid study 2.2M / 5.5M / **14.9M** / 44.6M / 163M |
| RANS | simpleFoam Spalart-Allmaras, 500 iterations | text: k-omega SST |
| LES | pisoFoam Spalart-Allmaras DDES, dt 1e-4 s, 1 s | text: Smagorinsky |
| Reference area | 0.75 m2 | text: 0.52 m2 |
| **Result** | | **Cd 0.319, Cl -0.086** (closed wing, time-averaged LES); wingless Cd 0.272, Cl 0.033 |

**The paper's coefficients use Aref 0.75 m2.** A RANS run of this case on 1.66M cells gave Cd 0.46 with 0.52 m2.
With 0.75 m2 that becomes 0.319, the same value as the paper. So the benchmark keeps the case value, 0.75 m2.

The five RL7-8 ... RL11-12 cases (one level apart) match the five grids of the paper's grid study, so RL9-10 is most
likely the 14.9M-cell grid the paper chose. The full benchmark (mesh, 500 SA iterations, 1 s of DDES) takes a long time
on an 8-core PC.

## 2. OpenFOAM motorBike tutorial, simpleFoam (RANS)

OpenFOAM v2606 `incompressible/simpleFoam/motorBike`: k-omega SST, 20 m/s, Aref 0.75 m2, lRef 1.42 m, 500 iterations, 355k cells.

| Source | Cd | Cl | Cm |
|---|---|---|---|
| Vespa Labs, OpenFOAM 2.1.1 | 0.416 | 0.066 | 0.151 |
| ENCCS course log, v1912 | 0.411 | | |
| AIP Conf. Proc. 2020 (doi 10.1063/5.0025199) | 0.41 | 0.06 | 0.16 |
| **4D CASE CFD, v2606, 8 cores (reference PC)** | **0.411** | **0.077** | **0.155** |
| v2606, 4 cores, tutorial Allrun steps (reference PC) | 0.417 | 0.074 | 0.154 |

Pass bands: Cd within 5 %, Cl and Cm within 0.02. The run takes about 4 minutes on 8 cores.

## 3. OpenFOAM motorBike tutorial, pisoFoam (LES)

OpenFOAM v2606 `incompressible/pisoFoam/LES/motorBike`: Spalart-Allmaras start (500 iterations), then Spalart-Allmaras
DDES, dt 1e-4 s, 0.7 s, 20 m/s, 3.2M cells. No published coefficients were found for this case. The reference is a v2606
run on a reference PC (8-core Ryzen 7 5800X): 0.15 s of DDES on 4 cores, mean over 0.05-0.15 s, Cd 0.455, Cl 0.069, Cm 0.178. Its steady SA start gave
Cd 0.476 and Cl 0.059. It took 2.9 h for 0.15 s on 4 cores, so the full 0.7 s takes about 13 h on 4 cores or about 7 h on 8.

## Runtimes measured on a reference PC (8-core Ryzen 7 5800X, 64 GB)

| Case | Cells | Meshing | Solver |
|---|---|---|---|
| Tutorial RANS | 355k | 48 s (8 cores) | 500 iterations in 2.7 min (8 cores) |
| Tutorial LES | 3.2M | 7.5 min (4 cores) | SA 500 it 27 min; DDES ~7 s / step (4 cores) |
| RL9-10, Quick preset | 1.66M | 13 min (1 core) | 11 s / iteration (1 core) |
