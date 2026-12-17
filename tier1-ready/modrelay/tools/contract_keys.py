"""The Hub contract keys, as declared in include/modrelay/config.h, for build scripts."""
import re
from pathlib import Path

_HEADER = Path(__file__).resolve().parents[1] / "include/modrelay/config.h"
KEYS = dict(re.findall(r'^#define (MR_\w+_KEY) "([^"]+)"', _HEADER.read_text(encoding="utf-8"), re.M))
