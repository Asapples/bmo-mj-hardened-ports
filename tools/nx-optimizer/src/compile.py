import platform
import subprocess
import os
import shutil
from PIL import Image
from configuration.settings import *

latest_version = Version.strip("manager-")
program_name = "NX Optimizer"

if __name__ == "__main__":
    if platform.system() == "Windows":
        command = [
            "pyinstaller",
            "run.py",
            "--onefile",
            "--clean",
            "--log-level=WARN",
            f"--name={program_name} {latest_version}",
            "--add-data",
            "GUI;GUI",
            "--add-data",
            "Localization;Localization",
            "--add-data",
            "PatchInfo;PatchInfo",
            "--icon",
            "GUI/LOGO.ico",
            "--collect-all",
            "tkinterdnd2"
        ]
        subprocess.run(command, check=True)

    elif platform.system() == "Linux":
        arch = platform.machine()
        if arch == "aarch64":
            program_name += " Arm64"
        shutil.rmtree("AppDir", ignore_errors=True)
        command = [
            "pyinstaller",
            "--onedir",
            "--name=nx-optimizer",
            "--distpath=AppDir/usr/lib",
            "run.py",
            "--add-data",
            "GUI:GUI",
            "--add-data",
            "Localization:Localization",
            "--add-data",
            "PatchInfo:PatchInfo",
            "--hidden-import=PIL",
            "--hidden-import=PIL._tkinter_finder",
            "--hidden-import=PIL._tkinter",
            "--hidden-import=ttkbootstrap",
            "--collect-all",
            "tkinterdnd2"
        ]
        subprocess.run(command, check=True)

        os.symlink("usr/lib/nx-optimizer/nx-optimizer", "AppDir/AppRun")
        Image.open("GUI/LOGO.png").resize((256, 256)).save("AppDir/nx-optimizer.png")
        with open("AppDir/nx-optimizer.desktop", "w") as desktop:
            desktop.write(
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=NX Optimizer\n"
                "Exec=nx-optimizer\n"
                "Icon=nx-optimizer\n"
                "Categories=Game;\n"
            )

        appimagetool = os.environ.get("APPIMAGETOOL_PATH") or shutil.which("appimagetool")
        if appimagetool is None:
            raise RuntimeError(
                f"appimagetool not found on PATH and APPIMAGETOOL_PATH is not set. "
                f"Download appimagetool-{arch}.AppImage from https://github.com/AppImage/appimagetool/releases, "
                f"verify its SHA-256 checksum, mark it executable, and place it on PATH or set APPIMAGETOOL_PATH."
            )

        os.makedirs("dist", exist_ok=True)
        subprocess.run(
            [appimagetool, "AppDir", f"dist/{program_name} {latest_version}.AppImage"],
            check=True,
            env={**os.environ, "ARCH": arch, "APPIMAGE_EXTRACT_AND_RUN": "1"},
        )

    elif platform.system() == "Darwin":
        command = [
            "pyinstaller",
            "--onefile",
            "--windowed",
            "--noconfirm",
            f"--name={program_name}",
            "run.py",
            "--add-data",
            "Localization:Localization",
            "--add-data",
            "GUI:GUI",
            "--add-data",
            "PatchInfo:PatchInfo",
            "--icon",
            "GUI/LOGO.icns",
            "--hidden-import=PIL",
            "--hidden-import=PIL._tkinter_finder",
            "--hidden-import=ttkbootstrap",
            "--collect-all",
            "tkinterdnd2"
        ]
        subprocess.run(command, check=True)
        if os.path.exists(f"dist/{program_name}"):
            os.remove(f"dist/{program_name}")
