"""c4d_bg.py - start 4D CASE for automated work without disturbing the person at the PC.

    import sys; sys.path.insert(0, r'<folder of this file>'); import c4d_bg
    app = c4d_bg.App(port=47971, home=r'...\\projects\\X\\app', pid=r'...\\projects\\X\\logs\\app.pid', soft=r'...\\softcache', limit_gb=16)
    app.start(); app.stop(); app.running()
    ren = c4d_bg.App(port=47976, home=r'...\\app_render\\4DCASE_RENDERING_0.8.10', pid=..., data=r'...\\app_render\\data')     4D CASE RENDERING; data = its private APPDATA
    c4d_bg.run([...]) / c4d_bg.popen([...])      subprocess without a console window, for every helper program

  * home holds bin\\4DCASE.exe, python\\, resources\\ and user\\ (own settings). The program needs 4D CASE 0.1.1 (background mode): no window,
    no focus, no mouse, no keyboard, no dialogs. Pictures: view.render, films: view.film and ui.film, whole window: ui.film with a .png path.
  * One memory guard per app. It asks Windows directly and starts no program.
RULES  never tasklist / taskkill in a loop; never creationflags 0x8 (DETACHED_PROCESS): a program without a console makes Windows open a NEW
       black window for every console program it starts. Use NO_WINDOW (0x08000000): its children share one invisible console."""
import ctypes, json, os, socket, subprocess, sys, time
from ctypes import wintypes as W

NO_WINDOW, NEW_GROUP, BELOW_NORMAL = 0x08000000, 0x200, 0x4000
K = ctypes.WinDLL('kernel32', use_last_error=True)
K.OpenProcess.restype = W.HANDLE; K.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
K.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]; K.TerminateProcess.argtypes = [W.HANDLE, W.UINT]; K.CloseHandle.argtypes = [W.HANDLE]
K.QueryFullProcessImageNameW.argtypes = [W.HANDLE, W.DWORD, W.LPWSTR, ctypes.POINTER(W.DWORD)]
K.CreateMutexW.restype = W.HANDLE; K.CreateMutexW.argtypes = [ctypes.c_void_p, W.BOOL, W.LPCWSTR]
class _MC(ctypes.Structure): _fields_ = [('cb', W.DWORD), ('faults', W.DWORD)] + [(n, ctypes.c_size_t) for n in ('peak_ws', 'ws', 'a', 'b', 'c', 'd', 'page', 'peak_page')]
K.K32GetProcessMemoryInfo.argtypes = [W.HANDLE, ctypes.POINTER(_MC), W.DWORD]

def _open(pid, exe='4DCASE'):
    """handle of a live process whose program name starts with exe, else None (a pid can be given to another program later)"""
    h = K.OpenProcess(0x101401, False, int(pid))          # wait, read, query, end
    if not h: return None
    b = ctypes.create_unicode_buffer(1024); n = W.DWORD(1024)
    if K.WaitForSingleObject(h, 0) == 0x102 and K.QueryFullProcessImageNameW(h, 0, b, ctypes.byref(n)) and os.path.basename(b.value).upper().startswith(exe.upper()): return h
    K.CloseHandle(h); return None
def memory(h):
    m = _MC(); m.cb = ctypes.sizeof(m); K.K32GetProcessMemoryInfo(h, ctypes.byref(m), m.cb); return m.ws
def alive(pid, exe='4DCASE'):
    h = _open(pid, exe)
    if h: K.CloseHandle(h)
    return bool(h)
def run(cmd, **k): k['creationflags'] = k.get('creationflags', 0) | NO_WINDOW; return subprocess.run(cmd, **k)
def popen(cmd, **k): k['creationflags'] = k.get('creationflags', 0) | NO_WINDOW; return subprocess.Popen(cmd, **k)

class App:
    def __init__(self, port, home, pid, soft=None, limit_gb=16, size='1700x1100', env=None, low=True, data=None):
        self.data = data      # given: 4D CASE RENDERING with this private APPDATA folder
        self.port, self.home, self.pidfile, self.soft, self.limit, self.size, self.env, self.low = port, home, pid, soft, limit_gb, size, env or {}, low
    def pid(self):
        try: return int(open(self.pidfile).read().strip())
        except (OSError, ValueError): return None
    def running(self): p = self.pid(); return bool(p and alive(p))
    def stop(self, wait=60):
        """ends this copy only; save the design first"""
        p = self.pid(); h = p and _open(p)
        if h:
            K.TerminateProcess(h, 1); K.WaitForSingleObject(h, int(wait * 1000)); K.CloseHandle(h)
        if os.path.exists(self.pidfile): os.remove(self.pidfile)
    def start(self, wait=180):
        exe = os.path.join(self.home, 'bin', '4DCASE_RENDERING.exe' if self.data else '4DCASE.exe'); key = 'C4DR_BACKGROUND' if self.data else 'C4D_BACKGROUND'
        if key.encode() not in open(exe, 'rb').read(): raise RuntimeError(exe + ' has no background mode (4D CASE 0.1.1, RENDERING 0.8.10 or newer needed): it would open a window')
        self.stop()
        with socket.socket() as s:
            if s.connect_ex(('127.0.0.1', self.port)) == 0: raise RuntimeError(f'port {self.port} is used by another program')
        os.makedirs(os.path.dirname(self.pidfile), exist_ok=True); e = dict(os.environ); e[key] = self.size
        if self.data:                                   # RENDERING reads its port from its settings
            f = os.path.join(self.data, '13STUDIO', '4DCASE_RENDERING', 'settings.json'); os.makedirs(os.path.dirname(f), exist_ok=True)
            try: j = json.load(open(f, encoding='utf-8'))
            except (OSError, ValueError): j = {}
            j.setdefault('ui', {}).update(mcpEnabled=True, mcpPort=self.port); j['ui'].setdefault('startWithSample', False); json.dump(j, open(f, 'w', encoding='utf-8'), indent=1); e['APPDATA'] = self.data
        else:
            user = os.path.join(self.home, 'user'); os.makedirs(user, exist_ok=True); e.update(CASE4D_PORT_OVERRIDE=str(self.port), C4D_USER_DIR=user)
        e.update(self.env)
        if self.soft: e['C4D_SOFT_CACHE'] = self.soft
        f = NEW_GROUP | NO_WINDOW | (BELOW_NORMAL if self.low else 0)
        p = subprocess.Popen([exe] if self.data else [exe, '--mcp'], env=e, cwd=os.path.dirname(exe), stdin=-3, stdout=-3, stderr=-3, creationflags=f)
        open(self.pidfile, 'w').write(str(p.pid))
        subprocess.Popen([sys.executable, os.path.abspath(__file__), 'guard', self.pidfile, str(self.limit)], stdin=-3, stdout=-3, stderr=-3, creationflags=NEW_GROUP | NO_WINDOW)
        end = time.time() + wait
        while time.time() < end:
            if p.poll() is not None: raise RuntimeError(f'4D CASE ended at once, code {p.returncode}')
            try: socket.create_connection(('127.0.0.1', self.port), 1).close(); return p.pid
            except OSError: time.sleep(.5)
        raise RuntimeError('4D CASE does not answer')

def guard(pidfile, limit_gb):
    """ends the app above the limit; ends itself with the app, or when the pid file names another one"""
    p = open(pidfile).read().strip(); m = K.CreateMutexW(None, False, 'c4d_guard_' + p)
    if not m or ctypes.get_last_error() == 183: return                      # this app has a guard already
    h = _open(p)
    while h and K.WaitForSingleObject(h, 3000) == 0x102:
        try:
            if open(pidfile).read().strip() != p: break
        except OSError: break
        b = memory(h)
        if b > limit_gb * 1e9:
            K.TerminateProcess(h, 1); open(os.path.join(os.path.dirname(pidfile), 'wd.txt'), 'a').write(time.strftime('%Y-%m-%d %H:%M:%S') + f' pid {p} stopped at {b/1e9:.1f} GB\n'); break

if __name__ == '__main__' and len(sys.argv) > 3 and sys.argv[1] == 'guard': guard(sys.argv[2], float(sys.argv[3]))
