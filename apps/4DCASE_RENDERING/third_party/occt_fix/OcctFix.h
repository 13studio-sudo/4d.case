#pragma once
// Repairs one function of the Open CASCADE 7.9.3 library of MSYS2 while the program runs. See README.md in this folder.
namespace occtfix { bool install(); }      // true: the repaired function is in use. Call once at the start, before other threads run.
