"""stage.py <app> [--out folder] : puts one built app, ready to run, in "4DCASE_HYBRID_X/<app>/".
The program, the DLLs it needs, resources, Python and MCP files, licences. Standard library only."""
import argparse, glob, os, re, shutil, subprocess, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); J = os.path.join
a = argparse.ArgumentParser(); a.add_argument('app'); a.add_argument('--root', default=R); a.add_argument('--out'); a.add_argument('--ucrt', default=os.path.dirname(os.path.dirname(sys.executable)))
a = a.parse_args()
APPS = {  # program in the build folder, launcher, folders that ship, extra DLLs loaded at run time
    '4DCASE': ('bin/4DCASE.exe', 'launcher/4D CASE.exe', ('resources', 'python', 'addins', 'docs', 'licenses'), []),
    '4DCASE_CFD': ('4DCASE_CFD.exe', '4D CASE CFD.exe', ('resources', 'python', 'samples', 'docs', 'licenses'), []),
    '4DCASE_RENDERING': ('4DCASE_RENDERING.exe', '4D CASE RENDERING.exe', ('resources', 'python', 'samples', 'docs', 'licenses'), ['libOpenImageDenoise_device_cpu.dll']),
    '4DCASE_HUB': ('4D CASE HUB.exe', None, ('resources', 'python', 'tools', 'licenses'), [])}
exe, launcher, dirs, extra = APPS[a.app]
src = J(a.root, 'apps', a.app); bld = J(src, 'build', 'msys2'); out = J(a.out or J(a.root, '4DCASE_HYBRID_X'), a.app); ubin = J(a.ucrt, 'bin')
if not os.path.exists(J(bld, exe)): sys.exit('not built: ' + J(bld, exe))
binv = out if a.app == '4DCASE_HUB' else J(out, 'bin')
os.makedirs(binv, exist_ok=True)

def imports(f):
    t = subprocess.run([J(ubin, 'objdump.exe'), '-p', f], capture_output=True, text=True, errors='replace').stdout
    return re.findall(r'DLL Name: (\S+)', t)

shutil.copy2(J(bld, exe), binv)
if launcher: shutil.copy2(J(bld, launcher), out)
todo, dlls = [J(bld, exe)] + [J(ubin, e) for e in extra], {}
for e in extra: dlls[e.lower()] = J(ubin, e)
while todo:
    for d in imports(todo.pop()):
        p = J(ubin, d)
        if d.lower() not in dlls and os.path.exists(p): dlls[d.lower()] = p; todo.append(p)
for p in dlls.values():
    t = J(binv, os.path.basename(p))
    if not os.path.exists(t) or os.path.getsize(t) != os.path.getsize(p): shutil.copy2(p, t)
for e in extra:   # MSYS2 names this DLL lib..., Open Image Denoise loads it without lib: ship both
    if e.startswith('lib'): shutil.copy2(J(ubin, e), J(binv, e[3:]))
no = shutil.ignore_patterns('__pycache__', '*.pyc', 'handoff', 'history', 'DEVELOPER.md', 'STRUCTURE.md')   # the last two are notes for the programmer with old paths
for d in dirs:
    if os.path.isdir(J(src, d)): shutil.copytree(J(src, d), J(out, d), ignore=no, dirs_exist_ok=True)
for f in ('VERSION', 'README.md', 'CHANGELOG.md', 'CREDITS.md', 'LICENSE'):
    if os.path.exists(J(src, f)): shutil.copy2(J(src, f), out)
if dlls:   # the licence of every MSYS2 package whose DLL ships
    pac = J(os.path.dirname(a.ucrt), 'usr', 'bin', 'pacman.exe'); names = []
    if os.path.exists(pac):
        names = sorted(set(subprocess.run([pac, '-Qqo'] + ['/ucrt64/bin/' + os.path.basename(p) for p in dlls.values()], capture_output=True, text=True, errors='replace').stdout.split()))
    for n in names:
        s = n.replace('mingw-w64-ucrt-x86_64-', ''); l = J(a.ucrt, 'share', 'licenses', s)
        if os.path.isdir(l): shutil.copytree(l, J(out, 'licenses', 'msys2', s), dirs_exist_ok=True)
    os.makedirs(J(out, 'licenses', 'msys2'), exist_ok=True)
    if names: open(J(out, 'licenses', 'msys2', 'PACKAGES.txt'), 'w').write('\n'.join(names) + '\n')
print('ready: %s (%d DLLs)' % (out, len(dlls)))
