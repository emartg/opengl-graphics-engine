#!/usr/bin/env python3
"""
generate_skyboxes.py
This script generates the sample skyboxes of the engine, each a cubemap of six JPEG faces (posx, negx, posy, negy,
posz, negz) in its own folder: outdoor skies (computed with a single-scattering model of the atmosphere) and a workshop
in a basement (rendered with a small ray tracer). The engine draws a skybox with the values of its images as they are,
without exposure or tone mapping, so the colors are computed in linear light and converted here to what is displayed.

Usage (from the root of the repository; it needs NumPy and Pillow):
    python tools/generate_skyboxes.py                     all the skyboxes, in assets/skyboxes/faces/sample
    python tools/generate_skyboxes.py day_sky --size 512  one skybox, with smaller faces (for a quick look)

The results are the same on every run.
"""

import argparse
import concurrent.futures
import functools
import os
import pathlib

import numpy as np
from PIL import Image

FACES = ("posx", "negx", "posy", "negy", "posz", "negz")
DEFAULT_SIZE = 2048
DEFAULT_OUTPUT = pathlib.Path(__file__).resolve().parent.parent / "assets" / "skyboxes" / "faces" / "sample"


# Common functions
# ----------------
def face_directions(face, size, rows):
    """Unit directions of the pixels of some rows of a face, with the orientation that OpenGL gives to each face."""
    s = (np.arange(size, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
    t = (np.asarray(rows, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
    s, t = np.meshgrid(s, t)
    one = np.ones_like(s)
    x, y, z = {
        "posx": (one, -t, -s),
        "negx": (-one, -t, s),
        "posy": (s, one, t),
        "negy": (s, -one, -t),
        "posz": (s, -t, one),
        "negz": (-s, -t, -one),
    }[face]
    d = np.stack([x, y, z], axis=-1).reshape(-1, 3)
    return d / np.linalg.norm(d, axis=1, keepdims=True)


def smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
    return a + (b - a) * np.asarray(t, dtype=np.float32)[..., None]


def unit(v):
    v = np.asarray(v, dtype=np.float32)
    return v / np.linalg.norm(v)


def sun_direction(elevation, azimuth):
    """Direction towards the sun from its elevation and azimuth in degrees (azimuth 0 is +x, 90 is +z)."""
    el, az = np.radians(elevation), np.radians(azimuth)
    return unit([np.cos(el) * np.cos(az), np.sin(el), np.cos(el) * np.sin(az)])


def hash01(ix, iy, iz, seed):
    h = (ix.astype(np.uint32) * np.uint32(374761393)) ^ (iy.astype(np.uint32) * np.uint32(668265263))
    h ^= iz.astype(np.uint32) * np.uint32(2246822519)
    h ^= np.uint32(seed * 1103515245 % (2**32))
    h = (h ^ (h >> np.uint32(13))) * np.uint32(1274126177)
    h ^= h >> np.uint32(16)
    return h.astype(np.float32) / np.float32(2**32)


def value_noise(p, seed):
    cell = np.floor(p)
    f = p - cell
    f = f * f * (3.0 - 2.0 * f)
    c = cell.astype(np.int64)
    result = np.zeros(p.shape[0], dtype=np.float32)
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                weight = (f[:, 0] if dx else 1 - f[:, 0]) * (f[:, 1] if dy else 1 - f[:, 1]) * (f[:, 2] if dz else 1 - f[:, 2])
                result += weight * hash01(c[:, 0] + dx, c[:, 1] + dy, c[:, 2] + dz, seed)
    return result


def fbm(p, seed, octaves=5):
    total = np.zeros(p.shape[0], dtype=np.float32)
    amplitude, norm = 1.0, 0.0
    for octave in range(octaves):
        total += amplitude * value_noise(p * (2.0**octave), seed + octave)
        norm += amplitude
        amplitude *= 0.5
    return total / norm


# Outdoor skies
# -------------
PLANET_RADIUS = 6360e3
ATMOSPHERE_RADIUS = 6420e3
RAYLEIGH = np.array([5.8e-6, 13.5e-6, 33.1e-6])
MIE = 7e-6
# absorption of the ozone layer, which keeps the sky above a sunset blue
OZONE = np.array([0.65e-6, 1.88e-6, 0.085e-6])
RAYLEIGH_HEIGHT, MIE_HEIGHT = 8000.0, 1200.0
MIE_G = 0.76


def ray_to_atmosphere(origin_height, direction_y):
    r = PLANET_RADIUS + origin_height
    b = r * direction_y
    return -b + np.sqrt(np.maximum(b * b - (r * r - ATMOSPHERE_RADIUS**2), 0.0))


def ozone_density(height):
    return np.maximum(0.0, 1.0 - np.abs(height - 25e3) / 15e3)


@functools.lru_cache(maxsize=None)
def scattering_table(sun_elevation):
    """Radiance of the sky for each view elevation (rows) and azimuth away from the sun (columns)."""
    rows, columns = 192, 192
    elevation = (np.linspace(0.0, 1.0, rows) ** 2) * (np.pi / 2)
    azimuth = np.linspace(0.0, np.pi, columns)
    el, az = np.meshgrid(elevation, azimuth, indexing="ij")
    view = np.stack([np.cos(el) * np.cos(az), np.sin(el), np.cos(el) * np.sin(az)], axis=-1)
    s = np.radians(sun_elevation)
    sun = np.array([np.cos(s), np.sin(s), 0.0])

    steps, light_steps = 48, 12
    length = ray_to_atmosphere(2.0, view[..., 1])
    # more samples near the viewer, where the air is denser
    edges = (np.linspace(0.0, 1.0, steps + 1) ** 2)[:, None, None] * length[None]
    optical_r = np.zeros_like(length)
    optical_m = np.zeros_like(length)
    optical_o = np.zeros_like(length)
    total_r = np.zeros(view.shape)
    total_m = np.zeros(view.shape)
    for i in range(steps):
        ds = edges[i + 1] - edges[i]
        point = view * ((edges[i] + edges[i + 1]) * 0.5)[..., None]
        point[..., 1] += PLANET_RADIUS + 2.0
        radius = np.linalg.norm(point, axis=-1)
        height = np.maximum(radius - PLANET_RADIUS, 0.0)
        density_r = np.exp(-height / RAYLEIGH_HEIGHT) * ds
        density_m = np.exp(-height / MIE_HEIGHT) * ds
        optical_r += density_r
        optical_m += density_m
        optical_o += ozone_density(height) * ds
        b = point @ sun
        to_light = -b + np.sqrt(np.maximum(b * b - (radius**2 - ATMOSPHERE_RADIUS**2), 0.0))
        shadowed = (b < 0) & (b * b - (radius**2 - PLANET_RADIUS**2) > 0)
        light_r = np.zeros_like(length)
        light_m = np.zeros_like(length)
        light_o = np.zeros_like(length)
        light_edges = np.linspace(0.0, 1.0, light_steps + 1) ** 2
        for j in range(light_steps):
            ld = (light_edges[j + 1] - light_edges[j]) * to_light
            lp = point + sun * ((light_edges[j] + light_edges[j + 1]) * 0.5 * to_light)[..., None]
            h = np.maximum(np.linalg.norm(lp, axis=-1) - PLANET_RADIUS, 0.0)
            light_r += np.exp(-h / RAYLEIGH_HEIGHT) * ld
            light_m += np.exp(-h / MIE_HEIGHT) * ld
            light_o += ozone_density(h) * ld
        tau = RAYLEIGH * (optical_r + light_r)[..., None] + (MIE * 1.1 * (optical_m + light_m))[..., None]
        tau += OZONE * (optical_o + light_o)[..., None]
        attenuation = np.exp(-tau) * (~shadowed)[..., None]
        total_r += density_r[..., None] * attenuation
        total_m += density_m[..., None] * attenuation

    mu = np.clip(view @ sun, -1.0, 1.0)
    phase_r = 3.0 / (16.0 * np.pi) * (1.0 + mu * mu)
    g = MIE_G
    phase_m = 3.0 / (8.0 * np.pi) * (1 - g * g) * (1 + mu * mu) / ((2 + g * g) * (1 + g * g - 2 * g * mu) ** 1.5)
    return (20.0 * (total_r * RAYLEIGH * phase_r[..., None] + total_m * MIE * phase_m[..., None])).astype(np.float32)


def look_up(table, d, sun):
    rows, columns = table.shape[:2]
    elevation = np.arcsin(np.clip(d[:, 1], 0.0, 1.0))
    r = np.sqrt(elevation / (np.pi / 2)) * (rows - 1)
    flat = np.hypot(d[:, 0], d[:, 2])
    cos_az = (d[:, 0] * sun[0] + d[:, 2] * sun[2]) / np.maximum(flat * np.hypot(sun[0], sun[2]), 1e-6)
    c = np.arccos(np.clip(cos_az, -1.0, 1.0)) / np.pi * (columns - 1)
    r0, c0 = np.minimum(r.astype(int), rows - 2), np.minimum(c.astype(int), columns - 2)
    fr, fc = (r - r0)[:, None], (c - c0)[:, None]
    top = table[r0, c0] * (1 - fc) + table[r0, c0 + 1] * fc
    bottom = table[r0 + 1, c0] * (1 - fc) + table[r0 + 1, c0 + 1] * fc
    return top * (1 - fr) + bottom * fr


def display(radiance, exposure):
    """Linear light to the values of the image: a soft shoulder for the bright parts, then the display gamma."""
    return np.clip(1.0 - np.exp(-np.maximum(radiance, 0.0) * exposure), 0.0, 1.0) ** (1.0 / 2.2)


def saturate_colors(rgb, amount):
    grey = (rgb * np.array([0.2126, 0.7152, 0.0722], np.float32)).sum(axis=1, keepdims=True)
    return np.clip(grey + (rgb - grey) * amount, 0.0, 1.0)


def add_ground(sky, d, horizon, ground):
    """A plain grey ground below the horizon, which fades into the color of the horizon in the distance."""
    below = mix(np.asarray(horizon, dtype=np.float32), np.asarray(ground, dtype=np.float32), smoothstep(0.0, 0.09, -d[:, 1]))
    return mix(below, sky, smoothstep(-0.006, 0.004, d[:, 1]))


def clear_sky(d, table, sun, exposure, ground, sun_color, clouds=0.0):
    sky = saturate_colors(display(look_up(table, d, sun), exposure), 1.3)
    angle = np.arccos(np.clip(d @ sun, -1.0, 1.0))
    sky = sky + np.exp(-((angle / 0.05) ** 1.3))[:, None] * np.asarray(sun_color, dtype=np.float32) * 0.45
    if clouds > 0.0:
        layer = d / (np.maximum(d[:, 1], 0.0) + 0.14)[:, None]
        noise = fbm(layer * np.array([1.3, 1.0, 1.3], dtype=np.float32), 11, 6)
        cover = smoothstep(0.62 - 0.2 * clouds, 0.8, noise) * smoothstep(0.015, 0.2, d[:, 1])
        lit = np.asarray(sun_color, dtype=np.float32) * 0.2 + 0.76
        sky = mix(sky, lit, cover * 0.9)
    disc = np.asarray(sun_color, dtype=np.float32) * 0.25 + 0.75
    sky = mix(sky, disc, smoothstep(0.0115, 0.0095, angle))
    horizon = saturate_colors(display(look_up(table, np.array([unit([-sun[0], 0.02, -sun[2]])]), sun), exposure), 1.1)[0]
    return add_ground(np.clip(sky, 0.0, 1.0), d, mix(horizon, np.asarray(ground, dtype=np.float32), 0.35), ground)


def overcast_sky(d):
    up = np.clip(d[:, 1], 0.0, 1.0)
    sky = mix(np.array([0.78, 0.79, 0.81], np.float32), np.array([0.58, 0.61, 0.66], np.float32), up**0.6)
    layer = d / (np.maximum(d[:, 1], 0.0) + 0.2)[:, None]
    noise = fbm(layer * 1.1, 5, 6)
    sky = sky + ((noise - 0.5) * 0.22 * smoothstep(0.0, 0.25, d[:, 1]))[:, None]
    return add_ground(np.clip(sky, 0.0, 1.0), d, [0.62, 0.63, 0.64], [0.36, 0.36, 0.36])


def night_sky(d, size):
    up = np.clip(d[:, 1], 0.0, 1.0)
    sky = mix(np.array([0.075, 0.10, 0.17], np.float32), np.array([0.008, 0.012, 0.035], np.float32), up**0.5)
    # stars: at most one in each cell of a grid on the sphere, about a pixel and a half wide
    scale = 190.0
    cell = np.floor(d * scale).astype(np.int64)
    chance = hash01(cell[:, 0], cell[:, 1], cell[:, 2], 21)
    offset = np.stack([hash01(cell[:, 0], cell[:, 1], cell[:, 2], 31 + k) for k in range(3)], axis=1)
    distance = np.linalg.norm(d * scale - cell - (0.25 + 0.5 * offset), axis=1)
    radius = 1.1 * scale * 2.0 / size
    star = (chance > 0.987) * smoothstep(radius * 1.6, radius * 0.4, distance) * smoothstep(0.02, 0.2, d[:, 1])
    brightness = 0.25 + 0.75 * hash01(cell[:, 0], cell[:, 1], cell[:, 2], 41) ** 3
    sky = sky + (star * brightness)[:, None]
    moon = sun_direction(35.0, 250.0)
    angle = np.arccos(np.clip(d @ moon, -1.0, 1.0))
    sky = sky + np.exp(-((angle / 0.09) ** 1.2))[:, None] * np.array([0.10, 0.12, 0.17], np.float32)
    surface = 0.86 + 0.14 * fbm(d * 160.0, 3, 4)
    sky = mix(np.clip(sky, 0.0, 1.0), surface[:, None] * np.array([0.95, 0.96, 1.0], np.float32), smoothstep(0.022, 0.0205, angle))
    return add_ground(np.clip(sky, 0.0, 1.0), d, [0.07, 0.085, 0.12], [0.045, 0.047, 0.055])


# Workshop in a basement
# ----------------------
# the wall of the workbench is farther than the others, so that it does not look too close behind a scene
BACK = 1.3
ROOM_MIN = np.array([-3.4, 0.0, -3.0 - BACK], np.float32)
ROOM_MAX = np.array([3.4, 2.7, 3.0], np.float32)
EYE = np.array([0.0, 1.35, 0.0], np.float32)


def build_workshop():
    """The objects of the room: boxes (minimum, maximum, material) and cylinders (axis, base, radius, length, material)."""
    boxes, cylinders = [], []
    rng = np.random.default_rng(2)

    def box(x0, y0, z0, x1, y1, z1, material):
        if z1 <= -2.2:  # what belongs to the wall of the workbench moves back with it
            z0, z1 = z0 - BACK, z1 - BACK
        boxes.append((np.array([x0, y0, z0], np.float32), np.array([x1, y1, z1], np.float32), material))

    def cylinder(axis, x, y, z, radius, length, material):
        if material == "wire":  # the bulbs stay where their lights are
            pass
        elif z <= -2.2 and axis != 2:
            z -= BACK
        elif z <= -2.2:
            z, length = z - BACK, length + BACK
        cylinders.append((axis, np.array([x, y, z], np.float32), radius, length, material))

    # workbench along the back wall (-z), with its legs, lower shelf, and vice
    box(-1.9, 0.86, -3.0, 0.9, 0.93, -2.3, "bench_wood")
    for x in (-1.85, -0.55, 0.77):
        for z in (-2.95, -2.42):
            box(x, 0.0, z, x + 0.09, 0.86, z + 0.09, "dark_wood")
    box(-1.85, 0.28, -2.95, 0.85, 0.32, -2.36, "dark_wood")
    box(0.45, 0.93, -2.5, 0.68, 1.03, -2.3, "blue_metal")
    box(0.52, 1.03, -2.52, 0.61, 1.12, -2.28, "metal")
    box(-1.65, 0.93, -2.85, -1.15, 1.17, -2.55, "red_paint")
    box(-1.55, 1.17, -2.72, -1.25, 1.20, -2.68, "metal")
    for x, r, h, m in ((-0.85, 0.07, 0.19, "tin"), (-0.68, 0.055, 0.14, "green_paint"), (-0.52, 0.045, 0.22, "tin"), (0.1, 0.08, 0.1, "tin")):
        cylinder(1, x, 0.93, -2.75, r, h, m)
    box(-0.35, 0.93, -2.62, 0.2, 0.955, -2.45, "light_wood")
    box(-1.5, 0.32, -2.85, -0.8, 0.62, -2.45, "cardboard")
    box(-0.3, 0.32, -2.9, 0.35, 0.55, -2.5, "blue_metal")

    # pegboard above the bench, with tools
    box(-1.8, 1.2, -3.0, 0.8, 2.05, -2.96, "pegboard")
    x = -1.68
    for i in range(11):
        length = float(rng.uniform(0.24, 0.5))
        box(x, 1.9 - length, -2.96, x + 0.032, 1.9, -2.935, "dark_wood" if i % 3 == 0 else "metal")
        head = float(rng.uniform(0.05, 0.12))
        top = 1.9 if i % 2 else 1.9 - length + 0.05
        box(x + 0.016 - head / 2, top - 0.05, -2.96, x + 0.016 + head / 2, top, -2.93, "red_paint" if i % 4 == 1 else "metal")
        x += 0.225

    # shelving on the right wall (+x), full of boxes and paint cans
    for z in (-2.2, -0.9, 0.4):
        for xx in (2.85, 3.34):
            box(xx, 0.0, z, xx + 0.05, 2.15, z + 0.05, "metal")
    for y in (0.18, 0.78, 1.38, 1.98):
        box(2.85, y, -2.2, 3.4, y + 0.035, 0.45, "shelf_wood")
        z = -2.12
        while z < 0.2:
            width = float(rng.uniform(0.2, 0.5))
            if rng.random() < 0.62:
                height = float(rng.uniform(0.16, 0.45)) if y < 1.9 else float(rng.uniform(0.12, 0.3))
                material = ("cardboard", "cardboard", "blue_metal", "green_paint", "white_paint")[int(rng.integers(5))]
                box(2.9, y + 0.035, z, 3.33, y + 0.035 + height, min(z + width, 0.35), material)
            else:
                for k in range(int(width / 0.17)):
                    material = ("tin", "red_paint", "white_paint")[int(rng.integers(3))]
                    cylinder(1, 3.05, y + 0.035, z + 0.09 + 0.17 * k, 0.075, 0.19, material)
            z += width + float(rng.uniform(0.04, 0.1))

    # door in the left wall (-x), with its frame and handle
    box(-3.4, 0.0, 0.55, -3.36, 2.12, 1.57, "door")
    for z0, z1 in ((0.47, 0.55), (1.57, 1.65)):
        box(-3.4, 0.0, z0, -3.34, 2.2, z1, "dark_wood")
    box(-3.4, 2.12, 0.47, -3.34, 2.2, 1.65, "dark_wood")
    box(-3.36, 1.0, 0.64, -3.30, 1.05, 0.74, "metal")

    # barrel, boxes, and planks on the floor
    cylinder(1, -2.85, 0.0, -2.45, 0.34, 0.92, "rust")
    for y in (0.14, 0.76):
        cylinder(1, -2.85, y, -2.45, 0.355, 0.045, "metal")
    box(-3.35, 0.0, -1.65, -2.75, 0.5, -1.05, "cardboard")
    box(-3.3, 0.5, -1.6, -2.85, 0.85, -1.15, "cardboard")
    for i in range(4):
        box(-2.42 + 0.11 * i, 0.0, -2.98, -2.33 + 0.11 * i, float(rng.uniform(1.7, 2.45)), -2.9, "light_wood" if i % 2 else "shelf_wood")

    # a cabinet and a ladder on the front wall (+z)
    box(-1.7, 0.0, 2.55, -0.4, 1.75, 3.0, "cabinet")
    box(-1.06, 0.06, 2.53, -1.04, 1.7, 2.55, "dark_wood")
    for x in (-1.15, -0.99):
        box(x, 0.9, 2.52, x + 0.035, 1.05, 2.55, "metal")
    for x in (0.9, 1.42):
        box(x, 0.0, 2.86, x + 0.06, 2.35, 2.92, "light_wood")
    for i in range(7):
        box(0.96, 0.28 + 0.3 * i, 2.87, 1.42, 0.32 + 0.3 * i, 2.91, "light_wood")

    # joists and pipes under the ceiling, and a stair going up behind the viewer
    for z in np.arange(-2.55 - BACK, 2.8, 0.85):
        box(-3.4, 2.52, z, 3.4, 2.7, z + 0.11, "joist")
    cylinder(0, -3.4, 2.42, -2.78, 0.055, 6.8, "copper")
    cylinder(0, -3.4, 2.29, -2.85, 0.04, 6.8, "metal")
    cylinder(2, -3.18, 2.40, -3.0, 0.07, 6.0, "metal")
    cylinder(1, -3.25, 0.0, -2.9, 0.045, 2.42, "copper")
    for i in range(8):
        box(2.1, 0.0, 0.95 + 0.24 * i, 3.4, 0.2 * (i + 1), 1.19 + 0.24 * i, "stair")

    # small high window in the back wall, in its frame
    box(1.25, 1.93, -3.0, 2.45, 2.0, -2.94, "white_paint")
    box(1.25, 2.4, -3.0, 2.45, 2.46, -2.94, "white_paint")
    for x in (1.25, 1.82, 2.39):
        box(x, 2.0, -3.0, x + 0.06, 2.4, -2.94, "white_paint")
    box(1.31, 2.0, -3.0, 2.39, 2.4, -2.985, "window")

    # bulbs hanging from their wires (the lights of the room are at the bulbs)
    for x, z in BULBS:
        cylinder(1, x, 2.17, z, 0.006, 0.4, "wire")
        cylinder(1, x, 2.12, z, 0.032, 0.055, "wire")
    return boxes, cylinders


BULBS = ((-0.55, -2.4), (1.25, 0.7))

BASE_COLORS = {
    "bench_wood": (0.30, 0.17, 0.08),
    "dark_wood": (0.12, 0.07, 0.04),
    "light_wood": (0.45, 0.30, 0.15),
    "shelf_wood": (0.27, 0.18, 0.10),
    "joist": (0.16, 0.10, 0.055),
    "pegboard": (0.36, 0.25, 0.13),
    "metal": (0.22, 0.23, 0.24),
    "tin": (0.42, 0.43, 0.44),
    "blue_metal": (0.04, 0.10, 0.24),
    "red_paint": (0.33, 0.03, 0.02),
    "green_paint": (0.05, 0.18, 0.09),
    "white_paint": (0.55, 0.54, 0.50),
    "cardboard": (0.34, 0.22, 0.11),
    "rust": (0.20, 0.07, 0.03),
    "copper": (0.38, 0.16, 0.08),
    "cabinet": (0.10, 0.16, 0.17),
    "door": (0.15, 0.09, 0.05),
    "stair": (0.24, 0.16, 0.09),
    "wire": (0.02, 0.02, 0.02),
    "window": (0.0, 0.0, 0.0),
}
GRAIN = ("bench_wood", "dark_wood", "light_wood", "shelf_wood", "joist", "pegboard", "door", "stair")


def intersect_box(origin, inverse, minimum, maximum):
    """Distance of the first hit of each ray with a box (infinite if it misses)."""
    t0 = (minimum - origin) * inverse
    t1 = (maximum - origin) * inverse
    near = np.minimum(t0, t1).max(axis=1)
    far = np.maximum(t0, t1).min(axis=1)
    return np.where((near <= far) & (near > 1e-3), near, np.inf)


def intersect_cylinder(origin, d, axis, base, radius, length):
    """Distance of the first hit of each ray with a closed cylinder along an axis (infinite if it misses)."""
    others = [k for k in range(3) if k != axis]
    o = origin - base
    ox, oz = o[..., others[0]], o[..., others[1]]
    dx, dz = d[:, others[0]], d[:, others[1]]
    a = dx * dx + dz * dz
    b = ox * dx + oz * dz
    c = ox * ox + oz * oz - radius * radius
    disc = b * b - a * c
    t = np.where(disc > 0, (-b - np.sqrt(np.maximum(disc, 0.0))) / np.maximum(a, 1e-9), np.inf)
    with np.errstate(invalid="ignore"):
        along = o[..., axis] + t * d[:, axis]
        best = np.where((t > 1e-3) & (along >= 0) & (along <= length), t, np.inf)
        for end in (0.0, length):
            tc = (end - o[..., axis]) / np.where(np.abs(d[:, axis]) < 1e-9, 1e-9, d[:, axis])
            inside = (ox + tc * dx) ** 2 + (oz + tc * dz) ** 2 <= radius * radius
            best = np.where((tc > 1e-3) & inside & (tc < best), tc, best)
    return best


def trace(d, boxes, cylinders):
    """First hit of each ray from the eye: distance, normal, and the index of the object (-1 for the room)."""
    inverse = 1.0 / np.where(np.abs(d) < 1e-9, 1e-9, d)
    walls = np.where(d > 0, ROOM_MAX - EYE, ROOM_MIN - EYE) * inverse
    t = walls.min(axis=1)
    axis = walls.argmin(axis=1)
    normal = np.zeros_like(d)
    normal[np.arange(len(d)), axis] = -np.sign(d[np.arange(len(d)), axis])
    owner = np.full(len(d), -1, dtype=np.int32)

    for index, (minimum, maximum, _) in enumerate(boxes):
        hit = intersect_box(EYE, inverse, minimum, maximum)
        closer = hit < t
        if not closer.any():
            continue
        t = np.where(closer, hit, t)
        owner[closer] = index
        point = EYE + d[closer] * hit[closer, None]
        centre, half = (minimum + maximum) / 2, (maximum - minimum) / 2
        local = (point - centre) / half
        face = np.abs(local).argmax(axis=1)
        n = np.zeros_like(point)
        n[np.arange(len(point)), face] = np.sign(local[np.arange(len(point)), face])
        normal[closer] = n

    for index, (axis_c, base, radius, length, _) in enumerate(cylinders):
        hit = intersect_cylinder(EYE, d, axis_c, base, radius, length)
        closer = hit < t
        if not closer.any():
            continue
        t = np.where(closer, hit, t)
        owner[closer] = len(boxes) + index
        point = EYE + d[closer] * hit[closer, None] - base
        along = point[:, axis_c].copy()
        point[:, axis_c] = 0.0
        n = point / np.maximum(np.linalg.norm(point, axis=1, keepdims=True), 1e-6)
        for end, sign in ((0.0, -1.0), (length, 1.0)):
            cap = np.abs(along - end) < 1e-3
            n[cap] = 0.0
            n[cap, axis_c] = sign
        normal[closer] = n
    return t, normal, owner


def surface_colors(point, normal, owner, boxes, cylinders):
    """Color (linear) of each hit, with the patterns of the walls, the floor, and the wood."""
    color = np.zeros_like(point)
    broad = fbm(point * 2.2, 8, 4)
    fine = fbm(point * 28.0, 9, 3)

    names = [b[2] for b in boxes] + [c[4] for c in cylinders]
    for index, name in enumerate(names):
        mine = owner == index
        if not mine.any():
            continue
        base = np.array(BASE_COLORS[name], np.float32)
        shade = 0.82 + 0.36 * broad[mine]
        if name in GRAIN:
            p = point[mine]
            stripes = value_noise(p * np.array([3.0, 55.0, 55.0], np.float32), 14)
            shade = shade * (0.78 + 0.44 * stripes)
        if name == "pegboard":
            p = point[mine]
            hole = np.hypot(np.mod(p[:, 0], 0.08) - 0.04, np.mod(p[:, 1], 0.08) - 0.04) < 0.009
            shade = np.where(hole, 0.25, shade)
        color[mine] = base * shade[:, None]

    room = owner < 0
    floor = room & (normal[:, 1] > 0.5)
    ceiling = room & (normal[:, 1] < -0.5)
    wall = room & (np.abs(normal[:, 1]) < 0.5)
    if floor.any():
        p = point[floor]
        concrete = np.array([0.21, 0.205, 0.195], np.float32) * (0.62 + 0.55 * broad[floor] + 0.28 * fine[floor])[:, None]
        stain = smoothstep(0.62, 0.75, fbm(p * 1.1, 12, 4))
        joint = (np.abs(np.mod(p[:, 0] + 1.1, 2.27) - 1.135) > 1.127) | (np.abs(np.mod(p[:, 2], 2.0) - 1.0) > 0.992)
        color[floor] = concrete * (1.0 - 0.38 * stain - 0.45 * joint)[:, None]
    if ceiling.any():
        color[ceiling] = np.array([0.10, 0.065, 0.04], np.float32) * (0.7 + 0.6 * fine[ceiling])[:, None]
    if wall.any():
        p = point[wall]
        u = np.where(np.abs(normal[wall, 0]) > 0.5, p[:, 2], p[:, 0])
        row = np.floor(p[:, 1] / 0.085)
        shifted = u + 0.12 * np.mod(row, 2)
        column = np.floor(shifted / 0.24)
        mortar = (np.mod(p[:, 1], 0.085) < 0.012) | (np.mod(shifted, 0.24) < 0.012)
        tone = hash01(column.astype(np.int64), row.astype(np.int64), (np.abs(normal[wall, 0]) > 0.5).astype(np.int64), 6)
        brick = mix(np.array([0.23, 0.075, 0.045], np.float32), np.array([0.34, 0.15, 0.08], np.float32), tone)
        brick = brick * (0.8 + 0.4 * fine[wall])[:, None]
        brick = np.where(mortar[:, None], np.array([0.27, 0.25, 0.22], np.float32) * (0.8 + 0.4 * fine[wall])[:, None], brick)
        # the lower part of the walls is damp and darker
        color[wall] = brick * (1.0 - 0.35 * smoothstep(0.75, 0.0, p[:, 1] + 0.5 * broad[wall] - 0.25))[:, None]
    return color


def occlusion(point, normal, owner, boxes, cylinders):
    """Soft darkening of the corners and of the places where objects touch."""
    factor = np.ones(len(point), dtype=np.float32)
    for axis in range(3):
        for limit in (ROOM_MIN[axis], ROOM_MAX[axis]):
            own_plane = (owner < 0) & (np.abs(point[:, axis] - limit) < 2e-3)
            distance = np.abs(point[:, axis] - limit)
            factor *= np.where(own_plane, 1.0, 1.0 - 0.38 * np.exp(-distance / 0.16))
    for index, (minimum, maximum, name) in enumerate(boxes):
        if name in ("window", "pegboard"):
            continue
        outside = np.maximum(np.maximum(minimum - point, point - maximum), 0.0)
        distance = np.linalg.norm(outside, axis=1)
        volume = float(np.prod(maximum - minimum))
        strength = min(0.45, 0.12 + volume)
        # only the surfaces that face the box are darkened by it
        facing = ((((minimum + maximum) / 2 - point) * normal).sum(axis=1) > 0) & (owner != index)
        factor *= np.where(facing, 1.0 - strength * np.exp(-distance / 0.09), 1.0)
    return factor


def visibility(origin, light, boxes, cylinders):
    """1 where a point sees the light, 0 where an object is between them."""
    to_light = light - origin
    distance = np.linalg.norm(to_light, axis=1)
    d = to_light / distance[:, None]
    inverse = 1.0 / np.where(np.abs(d) < 1e-9, 1e-9, d)
    visible = np.ones(len(origin), dtype=bool)
    for minimum, maximum, name in boxes:
        if name in ("window", "pegboard"):
            continue
        visible &= intersect_box(origin, inverse, minimum, maximum) >= distance
    for axis, base, radius, length, name in cylinders:
        if name == "wire" or radius < 0.05:
            continue
        visible &= intersect_cylinder(origin, d, axis, base, radius, length) >= distance
    return visible.astype(np.float32)


def workshop(d, scene, night):
    boxes, cylinders = scene
    t, normal, owner = trace(d, boxes, cylinders)
    point = EYE + d * t[:, None]
    albedo = surface_colors(point, normal, owner, boxes, cylinders)

    window_light = np.array([1.85, 2.15, -2.72 - BACK], np.float32)
    if night:
        ambient = np.array([0.022, 0.019, 0.017], np.float32)
        bulb_color, bulb_power = np.array([1.0, 0.66, 0.34], np.float32), 1.35
        window_color, window_power = np.array([0.25, 0.38, 0.75], np.float32), 0.35
        window_glow = np.array([0.10, 0.17, 0.38], np.float32)
    else:
        ambient = np.array([0.070, 0.072, 0.080], np.float32)
        bulb_color, bulb_power = np.array([1.0, 0.78, 0.52], np.float32), 1.25
        window_color, window_power = np.array([0.80, 0.90, 1.0], np.float32), 1.9
        window_glow = np.array([0.80, 0.88, 0.97], np.float32)

    light_sum = ambient * occlusion(point, normal, owner, boxes, cylinders)[:, None]
    lights = [((x, 2.08, z), bulb_color, bulb_power) for x, z in BULBS]
    lights.append((tuple(window_light), window_color, window_power))
    lifted = point + normal * 2e-3
    jitter = np.array([[0.07, 0.0, 0.05], [-0.07, 0.02, 0.0], [0.0, -0.02, -0.07]], np.float32)
    for position, color, power in lights:
        position = np.array(position, np.float32)
        to_light = position - point
        distance = np.linalg.norm(to_light, axis=1)
        facing = np.maximum((to_light * normal).sum(axis=1) / distance, 0.0)
        shadow = sum(visibility(lifted, position + offset, boxes, cylinders) for offset in jitter) / len(jitter)
        light_sum += (facing * shadow * power / (0.55 + distance**2))[:, None] * color

    image = display(albedo * light_sum, 1.35)

    # what shines by itself: the window and the bulbs
    names = [b[2] for b in boxes]
    glass = np.isin(owner, [i for i, n in enumerate(names) if n == "window"])
    image[glass] = window_glow * (0.85 + 0.15 * smoothstep(2.0, 2.4, point[glass, 1]))[:, None]
    for x, z in BULBS:
        bulb = np.array([x, 2.08, z], np.float32) - EYE
        along = d @ bulb
        miss = np.linalg.norm(d * along[:, None] - bulb, axis=1)
        seen = (along > 0) & (along - 0.1 < t)
        halo = np.exp(-(miss / 0.11) ** 1.4) * seen
        image = image + (halo * 0.35)[:, None] * bulb_color
        image = mix(np.clip(image, 0.0, 1.0), np.array([1.0, 0.95, 0.82], np.float32), smoothstep(0.052, 0.040, miss) * seen)
    return np.clip(image, 0.0, 1.0)


# Skyboxes
# --------
SKIES = {
    # name: elevation and azimuth of the sun in degrees, exposure, ground, color of the sun, clouds
    "day_sky": (49.0, 57.5, 1.05, (0.42, 0.42, 0.42), (1.0, 0.97, 0.90), 0.0),
    "cloudy_sky": (40.0, 57.5, 1.05, (0.40, 0.40, 0.40), (1.0, 0.97, 0.92), 0.8),
    "sunset_sky": (3.0, 250.0, 1.5, (0.22, 0.21, 0.21), (1.0, 0.72, 0.42), 0.35),
}
NAMES = (*SKIES, "overcast_sky", "night_sky", "basement_workshop", "basement_workshop_night")


BAND = 128


def render_band(name, face, size, first):
    """Renders some rows of one face of a skybox. Returns the face, the first row, and the pixels."""
    rows = range(first, min(first + BAND, size))
    d = face_directions(face, size, rows).astype(np.float32)
    if name in SKIES:
        elevation, azimuth, exposure, ground, sun_color, clouds = SKIES[name]
        rgb = clear_sky(d, scattering_table(elevation), sun_direction(elevation, azimuth), exposure, ground, sun_color, clouds)
    elif name == "overcast_sky":
        rgb = overcast_sky(d)
    elif name == "night_sky":
        rgb = night_sky(d, size)
    else:
        rgb = workshop(d, build_workshop(), name.endswith("night"))
    # a little noise before rounding, so that smooth gradients do not show bands
    noise = np.random.default_rng([FACES.index(face), first]).random((len(rows), size, 1))
    values = rgb.reshape(len(rows), size, 3) * 255.0 + noise - 0.5
    return face, first, np.clip(values + 0.5, 0, 255).astype(np.uint8)


def main():
    parser = argparse.ArgumentParser(description="Generates the sample skyboxes of the engine.")
    parser.add_argument("names", nargs="*", help=f"skyboxes to generate (default: all of them): {', '.join(NAMES)}")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE, help=f"width of each face in pixels (default: {DEFAULT_SIZE})")
    parser.add_argument("--output", type=pathlib.Path, default=DEFAULT_OUTPUT, help="folder that receives one folder per skybox")
    arguments = parser.parse_args()
    unknown = [name for name in arguments.names if name not in NAMES]
    if unknown:
        parser.error(f"unknown skybox: {', '.join(unknown)}")
    if arguments.size < 16:
        parser.error("the size of a face must be at least 16")

    size = arguments.size
    tasks = [(face, first) for face in FACES for first in range(0, size, BAND)]
    with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, (os.cpu_count() or 2) - 2)) as pool:
        for name in arguments.names or NAMES:
            folder = arguments.output / name
            folder.mkdir(parents=True, exist_ok=True)
            images = {face: np.zeros((size, size, 3), dtype=np.uint8) for face in FACES}
            faces, firsts = zip(*tasks)
            for face, first, pixels in pool.map(render_band, [name] * len(tasks), faces, [size] * len(tasks), firsts):
                images[face][first : first + len(pixels)] = pixels
            for face, image in images.items():
                Image.fromarray(image).save(folder / f"{face}.jpg", quality=92, subsampling=0)
            total = sum((folder / f"{face}.jpg").stat().st_size for face in FACES)
            print(f"{name}: {total / 1e6:.1f} MB in {folder}", flush=True)


if __name__ == "__main__":
    main()
