#!/usr/bin/env python3
"""Space Karting PAPP:  python game/spacekarting/build.py -> build/spacekarting/spacekarting.papp"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), "examples", "papp"))
import papp_common  # noqa: E402

SOURCES = ["main.c", "sim.c", "kart.c", "items.c", "ai.c", "track.c", "render.c", "hud.c", "audio.c", "gfx.c", "net.c"]

if __name__ == "__main__":
    print(papp_common.build("spacekarting", HERE, SOURCES))
