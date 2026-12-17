"""Builds the live player monitor (tools/monitor/monitor.cpp) into build/monitor/AgeOfCalamityMonitor.exe with MSYS2's
UCRT64 clang (C:/msys64/ucrt64/bin, or clang++ on PATH). The census key goes in build/monitor/monitor_key.txt (the
CENSUS_KEY secret of server/census); it is never committed. ACR_MONITOR_SAMPLE=<a saved /v1/census answer> shows that
file instead of asking the server."""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "monitor"


def tool(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    msys = Path("C:/msys64/ucrt64/bin") / f"{name}.exe"
    if msys.is_file():
        return str(msys)
    sys.exit(f"ERROR: {name} not found (install MSYS2 with the mingw-w64-ucrt-x86_64-clang package)")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / "assets" / "icon.ico", OUT / "icon.ico")
    (OUT / "monitor.rc").write_text('1 ICON "icon.ico"\n', encoding="ascii")
    subprocess.run([tool("llvm-windres"), "monitor.rc", "-O", "coff", "-o", "monitor.res.o"], cwd=OUT, check=True)
    subprocess.run([tool("clang++"), "-std=c++20", "-O2", "-s", "-municode", "-mwindows", "-static", "-Wall",
                    "-Wno-missing-braces", str(ROOT / "tools" / "monitor" / "monitor.cpp"), "monitor.res.o",
                    "-o", "AgeOfCalamityMonitor.exe", "-lgdiplus", "-lwinhttp", "-ldwmapi"],
                   cwd=OUT, check=True, stderr=subprocess.DEVNULL)
    print(f"monitor: {OUT / 'AgeOfCalamityMonitor.exe'}")


if __name__ == "__main__":
    main()
