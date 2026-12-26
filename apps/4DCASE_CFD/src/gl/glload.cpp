#include "glload.h"

#define GL_DEF(ret, name, ...) PFN_##name name = nullptr;
GLFUNCS(GL_DEF)
#undef GL_DEF

static void* getProc(const char* n) {
    void* p = (void*)wglGetProcAddress(n);
    if (p == nullptr || p == (void*)1 || p == (void*)2 || p == (void*)3 || p == (void*)-1) {
        static HMODULE lib = LoadLibraryW(L"opengl32.dll");
        p = (void*)GetProcAddress(lib, n);
    }
    return p;
}

bool loadGL() {
    bool ok = true;
#define GL_LOAD(ret, name, ...) name = (PFN_##name)getProc(#name); if (!name) ok = false;
    GLFUNCS(GL_LOAD)
#undef GL_LOAD
    return ok;
}
