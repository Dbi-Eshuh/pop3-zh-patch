import sys, os, subprocess
from pathlib import Path
sys.stdout.reconfigure(encoding="utf-8")

ROOT = str(Path(__file__).resolve().parents[1])
VENV_PY = os.path.join(ROOT, "venv", "Scripts", "python.exe")
PYTHON = VENV_PY if os.path.exists(VENV_PY) else sys.executable
SUBS = os.path.join(ROOT, "build", "subtitles.txt")
ATLAS = os.path.join(ROOT, "build", "font-atlas.bin")

ASCII = "".join(chr(c) for c in range(32, 127))
EXTRA = "，。！？：；、“”‘’（）《》【】…—·「」『』％＋－×÷～"


def main():
    text = open(SUBS, encoding="utf-8").read()
    charset = text + ASCII + EXTRA
    p = subprocess.run([PYTHON, os.path.join(ROOT, "tools", "make_atlas.py"), ATLAS, "40"],
                       input=charset.encode("utf-8"), capture_output=True)
    sys.stdout.write(p.stdout.decode("utf-8", "replace"))
    if p.returncode != 0:
        sys.stderr.write(p.stderr.decode("utf-8", "replace"))
        raise SystemExit("atlas build failed")
    print("atlas rebuilt from", SUBS)


if __name__ == "__main__":
    main()
