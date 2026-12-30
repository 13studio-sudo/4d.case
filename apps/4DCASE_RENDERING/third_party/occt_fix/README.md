# occt_fix

Two source files of Open CASCADE Technology 7.9.3, unchanged: `BRepClass3d_SClassifier.cxx` and `BRepClass3d_BndBoxTree.cxx`
(LGPL 2.1 with the OCCT exception, https://github.com/Open-Cascade-SAS/OCCT, tag V7_9_3).

Why they are here: in the MSYS2 build of `libTKTopAlgo.dll` (package 7.9.3-3, GCC 16.2) the compiler gave the search for a POINT the
code of the search for a LINE. The test "is this point inside the solid" then reads memory that was never set, and can end in an access
violation, for example while an IGES file is read or a solid is repaired. The source is right, only the compiled library is wrong.

`OcctFix.cpp` sends calls of that one function to the copy compiled here. It is compiled without the two optimisations that made the
mistake (`-fno-devirtualize -fno-ipa-icf -fno-ipa-cp`). It does nothing with another version of Open CASCADE. When a newer package is right, delete
this folder, its lines in `CMakeLists.txt` and the call `occtfix::install()`.
