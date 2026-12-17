"""Install the RomFS files from one ZIP into a fresh mod folder."""
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile
from zipfile import BadZipFile, ZipFile


ASSET_FOLDERS = {
    "ai", "audio", "common", "course", "data", "driver", "driveranim", "drivertex",
    "effect", "env", "font", "ghost", "kart", "layout", "mapobj", "message", "mii",
    "model", "movie", "pack", "racecommon", "shader", "sound", "stage", "trophy",
    "ui", "ui3d", "vehicle",
}
SKIP = {"__macosx", "exefs", "exefs_patches", "skyline"}
RESERVED = re.compile(r"(?i)(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[0-9¹²³])(?:\.|$)")


def entry_path(info):
    # Treat both separators the same on Windows and Linux. Never extract archive permissions or links.
    fields = info.orig_filename.replace("\\", "/").removesuffix("/").split("/")
    if any(not part or part in (".", "..") or part.endswith((".", " "))
           or any(ord(c) < 32 or c in '<>:"|?*' for c in part)
           or RESERVED.match(part.split(".", 1)[0].rstrip()) for part in fields):
        raise ValueError("O ZIP contém um caminho de arquivo inválido.")
    kind = stat.S_IFMT(info.external_attr >> 16)
    if kind not in (0, stat.S_IFREG, stat.S_IFDIR):
        raise ValueError("O ZIP contém um link ou arquivo especial.")
    return tuple(fields)


def contents(archive):
    files = []
    roots = set()
    loose = set()
    for info in archive.infolist():
        path = entry_path(info)
        keys = tuple(part.casefold() for part in path)
        if (info.orig_filename.endswith(("/", "\\")) or stat.S_ISDIR(info.external_attr >> 16)
                or any(part.startswith(".") or part in SKIP for part in keys)):
            continue
        files.append((info, path))
        if "romfs" in keys[:-1]:
            roots.add(path[:keys.index("romfs") + 1])
        elif (index := next((i for i, key in enumerate(keys[:-1]) if key in ASSET_FOLDERS), None)) is not None:
            loose.add(path[:index])
    candidates = roots or loose
    if len(candidates) > 1:
        raise ValueError("O ZIP contém mais de uma pasta de mod. Separe os mods em arquivos ZIP individuais.")
    if not candidates:
        raise ValueError("Não encontrei arquivos RomFS no ZIP.")
    root = next(iter(candidates))
    selected = []
    names = set()
    for info, path in files:
        if path[:len(root)] != root or len(path) <= len(root):
            continue
        relative = path[len(root):]
        if not roots and relative[0].casefold() not in ASSET_FOLDERS:
            continue
        key = tuple(part.casefold() for part in relative)
        if key in names:
            raise ValueError("O ZIP contém caminhos de arquivos duplicados.")
        names.add(key)
        selected.append((info, relative))
    if not selected:
        raise ValueError("Não encontrei arquivos RomFS no ZIP.")
    return selected


def install(package, target):
    if not package.is_file() or package.suffix.lower() != ".zip":
        raise ValueError("Selecione um arquivo ZIP do mod.")
    try:
        with ZipFile(package) as archive:
            selected = contents(archive)
            required = sum(info.file_size for info, _ in selected)
            if shutil.disk_usage(target.parent).free < required + (4 << 30):
                raise ValueError("Espaço insuficiente para instalar o mod e preservar a reserva de 4 GiB.")
            with tempfile.TemporaryDirectory(prefix=".import-", dir=target.parent) as scratch:
                staged = Path(scratch) / "romfs"
                for info, relative in selected:
                    dest = staged.joinpath(*relative)
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(info) as source, dest.open("xb") as output:
                        shutil.copyfileobj(source, output, 1024 * 1024)
                target.mkdir()
                try:
                    staged.rename(target / "romfs")
                except OSError:
                    target.rmdir()
                    raise
    except FileExistsError as error:
        raise ValueError("Já existe um mod ou caminho com esse nome.") from error
    except (BadZipFile, NotImplementedError, RuntimeError) as error:
        raise ValueError("Não foi possível ler o ZIP. Confira se ele é válido e está sem senha.") from error


if __name__ == "__main__":
    install(Path(sys.argv[1]), Path(sys.argv[2]))
