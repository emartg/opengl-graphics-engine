#!/usr/bin/env python3
"""
generate_preview_studio.py
This script generates the studio around the sphere in the previews of the materials, a cubemap of six PNG faces (posx,
negx, posy, negy, posz, negz): grey walls that are lighter towards the top, two soft lights (a large one at the upper
left, and a narrow one at the right) that a shiny material shows, and a checkered floor, which a mirror reflects and a
glass bends. The previews show the values of the images as they are, without exposure or tone mapping.

Usage (from the root of the repository; it needs NumPy and Pillow):
    python tools/generate_preview_studio.py
    python tools/generate_preview_studio.py --size 512 --output out/studio  larger faces, in another folder

The results are the same on every run.
"""

import argparse
import pathlib

import numpy as np
from PIL import Image

from generate_skyboxes import FACES, face_directions, smoothstep, unit

DEFAULT_SIZE = 256
DEFAULT_OUTPUT = pathlib.Path(__file__).resolve().parent.parent / "resources" / "studio"

# grey of the walls at the bottom and at the top
WALLS = (0.42, 0.74)
# each light: its direction, its brightness, and the cosines of the angles where it starts and where it is whole
LIGHTS = (
    ((-0.6, 0.65, 0.6), 0.55, 0.80, 0.88),
    ((1.0, 0.15, 0.25), 0.35, 0.93, 0.97),
)
# the squares of the floor: how many in a unit of length one unit below the camera, and their contrast
FLOOR_SCALE = 1.6
FLOOR_CONTRAST = 0.30


def studio(d):
    """Grey of the studio in each direction."""
    x, y, z = d[:, 0], d[:, 1], d[:, 2]
    value = WALLS[0] + (WALLS[1] - WALLS[0]) * smoothstep(-0.6, 0.7, y)

    # the floor, whose squares fade towards the horizon, where they would be smaller than a pixel
    is_floor = y < -0.02
    down = np.where(is_floor, -y, 1.0)
    squares = np.sin(x / down * FLOOR_SCALE * np.pi) * np.sin(z / down * FLOOR_SCALE * np.pi)
    floor = (smoothstep(-0.08, 0.08, squares) - 0.5) * FLOOR_CONTRAST * smoothstep(0.02, 0.30, down)
    value = value + np.where(is_floor, floor, 0.0)

    for direction, brightness, start, whole in LIGHTS:
        value = value + brightness * smoothstep(start, whole, d @ unit(direction))
    return np.clip(value, 0.0, 1.0)


def main():
    parser = argparse.ArgumentParser(description="Generates the studio of the previews of the materials.")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE, help=f"width of each face in pixels (default: {DEFAULT_SIZE})")
    parser.add_argument("--output", type=pathlib.Path, default=DEFAULT_OUTPUT, help="folder that receives the six images")
    arguments = parser.parse_args()
    if arguments.size < 16:
        parser.error("the size of a face must be at least 16")

    size = arguments.size
    arguments.output.mkdir(parents=True, exist_ok=True)
    for face in FACES:
        grey = (studio(face_directions(face, size, range(size))) * 255.0).astype(np.uint8).reshape(size, size)
        # three equal channels: an image of one channel is loaded as a red one
        Image.fromarray(np.repeat(grey[..., None], 3, axis=2)).save(arguments.output / f"{face}.png", optimize=True)
    total = sum((arguments.output / f"{face}.png").stat().st_size for face in FACES)
    print(f"studio: {total / 1e3:.0f} KB in {arguments.output}")


if __name__ == "__main__":
    main()
