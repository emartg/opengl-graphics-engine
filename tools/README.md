# Tools

Scripts that make files of the repository. They are not part of the build, and their results are committed, so nothing
here is needed to build or run the engine.

## `generate_skyboxes.py`

Makes the sample skyboxes of `assets/skyboxes/faces/sample`, each a cubemap of six JPEG faces:

| Skybox | What it shows |
|---|---|
| `day_sky`, `cloudy_sky`, `sunset_sky` | Skies computed with a single-scattering model of the atmosphere (Rayleigh, Mie, and ozone), over a plain grey ground |
| `overcast_sky`, `night_sky` | A covered sky, and a night with stars and the moon |
| `basement_workshop`, `basement_workshop_night` | A workshop in a basement, ray traced: brick walls, a workbench with its tools, shelves, stairs, and the light of two bulbs and a small window |

It needs Python 3.9 or newer, NumPy, and Pillow (`python -m pip install numpy pillow`). From the root of the repository:

```
python tools/generate_skyboxes.py
python tools/generate_skyboxes.py day_sky --size 512 --output out/skyboxes
```

The first command makes all of them with faces of 2048 pixels, which takes a while (the basement is ray traced); the
second makes one, smaller, in another folder, to try a change. A skybox of the engine is drawn with the values of its
images as they are, so the script writes what is to be seen.

## `generate_preview_studio.py`

Makes the studio around the sphere in the previews of the materials, `resources/studio`: a cubemap of six PNG faces of
256 pixels, with grey walls, two soft lights, and a checkered floor. It needs the same as the script above, whose
functions it uses:

```
python tools/generate_preview_studio.py
python tools/generate_preview_studio.py --size 512 --output out/studio
```

The second command makes larger faces in another folder, to try a change.
