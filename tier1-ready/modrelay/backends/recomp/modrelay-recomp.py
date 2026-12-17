"""Runs the toolkit from anywhere: python modrelay-recomp.py <command> ... (see --help)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from modrelay_recomp.__main__ import main  # noqa: E402

main()
