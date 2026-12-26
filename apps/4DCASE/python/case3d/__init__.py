"""case3d is now case4d. Older scripts keep working: import case3d gives the same module."""
import os as _os, sys as _sys
if "CASE4D_PORT" not in _os.environ and "CASE3D_PORT" in _os.environ:
    _os.environ["CASE4D_PORT"] = _os.environ["CASE3D_PORT"]
import case4d as _new
_new.Case3DError = _new.Case4DError
_new.Case3D = getattr(_new, "Case4D", None)
_sys.modules[__name__] = _new
