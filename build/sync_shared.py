"""sync_shared.py [--check]: copies the shared interface (design_system/shared_ui) into the four apps.
--check only reports copies that differ from the master and ends with 1 when there is one."""
import filecmp, os, shutil, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); M = os.path.join(R, 'design_system', 'shared_ui')
UI = ['C4dUi.h', 'C4dUi.cpp', 'C4dSuite.h', 'C4dSuite.cpp', 'C4dFolder.h', 'C4dFolder.cpp', 'C4dWindow.h']; ZIP = ['C4dZip.h', 'C4dZip.cpp']
TO = {'4DCASE': ('src/ui/suite', UI), '4DCASE_CFD': ('src/ui3d', UI + ZIP), '4DCASE_RENDERING': ('src/ui', UI + ZIP), '4DCASE_HUB': ('src/shared_ui', UI + ZIP)}
bad = 0
for app, (d, files) in TO.items():
    base = os.path.join(R, 'apps', app)
    if not os.path.isdir(base): print('missing:', app); continue
    for s, t in [(os.path.join(M, f), os.path.join(base, d, f)) for f in files] + [(os.path.join(M, 'python', 'open_model_chat.py'), os.path.join(base, 'python', 'open_model', 'open_model_chat.py'))]:
        if os.path.exists(t) and filecmp.cmp(s, t, False): continue
        bad += 1; print('differs:' if '--check' in sys.argv else 'copied:', os.path.relpath(t, R))
        if '--check' not in sys.argv: os.makedirs(os.path.dirname(t), exist_ok=True); shutil.copyfile(s, t)
sys.exit(1 if bad and '--check' in sys.argv else 0)
