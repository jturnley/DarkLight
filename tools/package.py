"""Collects the mod from the built DLL and data/ into dist/Dark Light, laid out as the game's Data folder."""
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dist" / "Dark Light"

if OUT.exists():
    shutil.rmtree(OUT)
shutil.copytree(ROOT / "data", OUT)
for name in ("DarkLight.dll", "DarkLight.pdb"):
    shutil.copy2(ROOT / "build" / "release" / name, OUT / "SKSE" / "Plugins" / name)
for name in ("COPYING.txt", "EXCEPTIONS.md", "README.md"):
    shutil.copy2(ROOT / name, OUT / name)
print(*sorted(str(path.relative_to(OUT)) for path in OUT.rglob("*") if path.is_file()), sep="\n")
