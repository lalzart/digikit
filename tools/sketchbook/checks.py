"""Checks shared by the Sketchbook OS 1.17 build."""

import hashlib
import json
from pathlib import Path

STOCK = "26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5"
STOCK_FILE = "Digitakt_II_OS1.17.syx"
ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_json(path):
    return json.loads(path.read_text())


def write_json(path, obj):
    path.write_text(json.dumps(obj, indent=2, sort_keys=True) + "\n")
