"""Recognize the carried-bag sort control on the current Steam Deck layout."""
from pathlib import Path
import os
import subprocess
import tempfile

import numpy as np
from PIL import Image

ICON = Path(__file__).with_name("bag-sort-indicator.png")


def inventory_visible(image):
    pixels = np.asarray(image.convert("RGB"), dtype=np.int16)
    pattern = np.asarray(Image.open(ICON).convert("RGB"), dtype=np.int16)
    height, width = pattern.shape[:2]
    # The gold arrow tip is an inexpensive first pass at all possible positions.
    y, x = np.where(np.max(np.abs(pixels - pattern[2, 8]), axis=2) < 7)
    for top, left in zip(y - 2, x - 8):
        if top < 0 or left < 0:
            continue
        patch = pixels[top:top+height,left:left+width]
        if patch.shape == pattern.shape and np.abs(patch-pattern).mean() < 6:
            return True
    return False


def current_inventory():
    env = dict(os.environ, DISPLAY=":0", GAMESCOPE_WAYLAND_DISPLAY="gamescope-0")
    focus = subprocess.run(["xprop","-root","GAMESCOPE_FOCUSED_APP"], env=env,
                           capture_output=True, text=True, timeout=2)
    if focus.returncode or focus.stdout.strip().split()[-1:] != ["219990"]:
        return None
    with tempfile.TemporaryDirectory(dir=os.environ["XDG_RUNTIME_DIR"]) as directory:
        frame = Path(directory) / "frame.png"
        subprocess.run(["gamescopectl","screenshot",str(frame)],env=env,
                       check=True,capture_output=True,timeout=2)
        import time
        for _ in range(15):
            try:
                with Image.open(frame) as image:
                    return inventory_visible(image)
            except (FileNotFoundError, OSError):
                time.sleep(.04)
        return None
