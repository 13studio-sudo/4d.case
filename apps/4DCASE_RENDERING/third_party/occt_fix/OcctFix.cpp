#include "OcctFix.h"
#include <Standard_Version.hxx>
#include <BRepClass3d_SClassifier.hxx>
#include <BRepClass3d_SolidExplorer.hxx>
#include <gp_Pnt.hxx>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#endif

namespace occtfix {
#if defined(_WIN32) && defined(__x86_64__) && OCC_VERSION_HEX == 0x070903
static void repaired(BRepClass3d_SClassifier* self, BRepClass3d_SolidExplorer& e, const gp_Pnt& p, const Standard_Real tol) { self->Perform(e, p, tol); }      // the copy compiled into this program
bool install() {
    static bool done = false; if (done) return true;
    HMODULE m = GetModuleHandleW(L"libTKTopAlgo.dll"); if (!m) return false;
    unsigned char* at = (unsigned char*)(void*)GetProcAddress(m, "_ZN23BRepClass3d_SClassifier7PerformER25BRepClass3d_SolidExplorerRK6gp_Pntd"); if (!at) return false;
    unsigned char jump[14] = {0xFF, 0x25, 0, 0, 0, 0}; void* to = (void*)&repaired; std::memcpy(jump + 6, &to, 8);      // jmp [rip]: the library's own calls go to the copy too
    DWORD old = 0; if (!VirtualProtect(at, sizeof jump, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(at, jump, sizeof jump); VirtualProtect(at, sizeof jump, old, &old); FlushInstructionCache(GetCurrentProcess(), at, sizeof jump);
    return done = true;
}
#else
bool install() { return false; }
#endif
}
