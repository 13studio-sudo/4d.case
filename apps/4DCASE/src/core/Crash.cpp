#ifdef _WIN32
#include <cstring>
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#endif
#include "core/Crash.h"
#include "core/Log.h"
#include "core/Util.h"
#include <Standard_Failure.hxx>
#include <exception>
#include <csignal>
#include <atomic>
#include <cctype>

namespace c4d {
namespace Crash {

static std::string s_dir;
static std::atomic<int> s_depth{0};      // guarded operations running (main thread; kernel worker threads count too)
static std::atomic<int> s_faults{0};     // kernel faults turned into exceptions this session

#ifdef _WIN32
static std::string moduleOf(DWORD64 addr, DWORD64* base) {
    HMODULE mod = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &mod)) {
        char name[MAX_PATH] = {0};
        GetModuleFileNameA(mod, name, MAX_PATH);
        *base = (DWORD64)mod;
        return fileName(name);
    }
    *base = 0;
    return "?";
}

static void writeReport(const std::string& title, CONTEXT* ctx) {
    std::string body = "4D CASE crash report\nversion: " C4D_VERSION "\ntime:    " + timeStamp() + "\nreason:  " + title + "\n\n--- stack (module+offset) ---\n";
    if (ctx) {
        HANDLE proc = GetCurrentProcess(), th = GetCurrentThread();
        SymInitialize(proc, nullptr, TRUE);
        STACKFRAME64 sf{};
        CONTEXT c = *ctx;
        sf.AddrPC.Offset = c.Rip; sf.AddrPC.Mode = AddrModeFlat;
        sf.AddrFrame.Offset = c.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
        sf.AddrStack.Offset = c.Rsp; sf.AddrStack.Mode = AddrModeFlat;
        for (int i = 0; i < 48; i++) {
            if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, th, &sf, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
            if (!sf.AddrPC.Offset) break;
            DWORD64 base = 0; std::string m = moduleOf(sf.AddrPC.Offset, &base);
            char sym[sizeof(SYMBOL_INFO) + 256] = {0};
            SYMBOL_INFO* si = (SYMBOL_INFO*)sym; si->SizeOfStruct = sizeof(SYMBOL_INFO); si->MaxNameLen = 255;
            DWORD64 disp = 0;
            std::string fn = SymFromAddr(proc, sf.AddrPC.Offset, &disp, si) ? std::string(si->Name) : std::string();
            body += strf("#%02d %s+0x%llx %s\n", i, m.c_str(), (unsigned long long)(sf.AddrPC.Offset - base), fn.c_str());
        }
    }
    body += "\n--- recent log ---\n";
    auto snap = Log::snapshot();
    size_t from = snap.size() > 60 ? snap.size() - 60 : 0;
    for (size_t i = from; i < snap.size(); i++) body += snap[i].stamp + " " + snap[i].msg + "\n";
    body += "\n--- status ---\nopen\n";
    std::error_code ec; fs::create_directories(P(s_dir), ec);
    writeFile(s_dir + "/" + timeStamp(true) + "_CRASH.txt", body);
}

// A hardware fault (access violation and the like) inside the geometry kernel used to end the program, e.g. a boolean
// cut whose tool sat exactly on a cut-open edge. While a guarded operation runs, a fault in OCCT (or the C/C++
// runtime it calls) is turned into an OCCT Standard_Failure thrown from the faulting point: the stack unwinds
// through OCCT's own SEH tables to the nearest guard, which marks the feature (or API call) failed. OCCT's worker
// threads (TBB / OSD_ThreadPool) pass the exception to the calling thread.
[[noreturn]] __attribute__((noinline, used)) static void kernelFaultThrow() {
    throw Standard_Failure("geometry kernel fault (access violation) - the operation was abandoned");
}
static std::atomic<unsigned long long> s_ownAt{0};
// the same for our own code, which is compiled with -fnon-call-exceptions: the operation fails, the design stays open
[[noreturn]] __attribute__((noinline, used)) static void ownFaultThrow() {
    const unsigned long long at = s_ownAt.load();
    throw std::runtime_error(strf("internal fault at 4DCASE.exe+0x%llx: the operation was abandoned. Please report it", at));
}
static bool ownModule(DWORD64 addr) { DWORD64 base = 0; moduleOf(addr, &base); return base && base == (DWORD64)GetModuleHandleW(nullptr); }

static bool recoverableModule(DWORD64 addr) {
    DWORD64 base = 0; std::string m = moduleOf(addr, &base);
    for (auto& ch : m) ch = (char)std::tolower((unsigned char)ch);
    return m.rfind("libtk", 0) == 0 || m.rfind("libstdc++", 0) == 0 || m.rfind("libgcc", 0) == 0 || m.rfind("libtbb", 0) == 0 ||
           m == "ucrtbase.dll" || m == "msvcrt.dll";
}

static LONG CALLBACK onFault(EXCEPTION_POINTERS* ep) {
    switch (ep->ExceptionRecord->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION: case EXCEPTION_IN_PAGE_ERROR: case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION: case EXCEPTION_INT_DIVIDE_BY_ZERO: case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: break;
    default: return EXCEPTION_CONTINUE_SEARCH;
    }
    if (s_depth.load() <= 0) return EXCEPTION_CONTINUE_SEARCH;
    // a call through a broken pointer of the kernel lands outside every module; the address it came from is on top of the stack
    CONTEXT* c = ep->ContextRecord; DWORD64 none = 0; bool wild = false, own = false;
    if (moduleOf((DWORD64)ep->ExceptionRecord->ExceptionAddress, &none) == "?" && c->Rip == (DWORD64)ep->ExceptionRecord->ExceptionAddress) {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery((void*)c->Rsp, &mi, sizeof mi) || mi.State != MEM_COMMIT || !recoverableModule(*(DWORD64*)c->Rsp)) return EXCEPTION_CONTINUE_SEARCH;
        wild = true;
    } else if (ownModule((DWORD64)ep->ExceptionRecord->ExceptionAddress)) own = true;
    else if (!recoverableModule((DWORD64)ep->ExceptionRecord->ExceptionAddress)) return EXCEPTION_CONTINUE_SEARCH;
    if (own) s_ownAt = (DWORD64)ep->ExceptionRecord->ExceptionAddress - (DWORD64)GetModuleHandleW(nullptr);
    if (s_faults.fetch_add(1) >= 500) return EXCEPTION_CONTINUE_SEARCH;    // runaway: let the crash report catch it
    if (!wild) { c->Rsp -= 8; *(DWORD64*)c->Rsp = c->Rip + (own ? 1 : 0); }   // looks like a call made at the faulting point (+ 1: the unwinder looks one byte before the return address)
    c->Rip = own ? (DWORD64)&ownFaultThrow : (DWORD64)&kernelFaultThrow;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static LONG WINAPI onUnhandled(EXCEPTION_POINTERS* ep) {
    static volatile LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_EXECUTE_HANDLER;
    writeReport(strf("unhandled exception 0x%08lx at %p", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress), ep->ContextRecord);
    if (!getenv("C4D_BACKGROUND") && !strstr(GetCommandLineA(), "--background")) MessageBoxA(nullptr, "4D CASE hit a fatal error.\nA crash report was saved to temp/error.", "4D CASE", MB_ICONERROR | MB_OK);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

static void onTerminate() {
    std::string what = "std::terminate";
    try { auto e = std::current_exception(); if (e) std::rethrow_exception(e); }
    catch (const std::exception& ex) { what += std::string(": ") + ex.what(); }
    catch (const Standard_Failure& f) { what += std::string(": OCCT ") + f.GetMessageString(); }
    catch (...) {}
#ifdef _WIN32
    CONTEXT ctx; RtlCaptureContext(&ctx); writeReport(what, &ctx);
    if (!getenv("C4D_BACKGROUND") && !strstr(GetCommandLineA(), "--background")) MessageBoxA(nullptr, "4D CASE hit a fatal error.\nA crash report was saved to temp/error.", "4D CASE", MB_ICONERROR | MB_OK);
#endif
    std::abort();
}

void install(const std::string& dir) {
    s_dir = dir;
#ifdef _WIN32
    SetUnhandledExceptionFilter(onUnhandled);
    AddVectoredExceptionHandler(1, onFault);
#endif
    std::set_terminate(onTerminate);
}

bool guard(const char* what, const std::function<void()>& fn, std::string* err) {
    std::string e;
    struct Depth { Depth() { s_depth++; } ~Depth() { s_depth--; } } depth;
    try { fn(); return true; }
    catch (const Standard_Failure& f) { e = std::string("OCCT: ") + (f.GetMessageString() ? f.GetMessageString() : "failure") + " (" + f.DynamicType()->Name() + ")"; }
    catch (const std::exception& ex) { e = ex.what(); }
    catch (...) { e = "unknown exception"; }
    if (err) *err = e;
    Log::error("%s failed: %s", what, e.c_str());
    return false;
}

int kernelFaults() { return s_faults.load(); }

} // namespace Crash
} // namespace c4d
