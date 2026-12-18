# Referenced model debug dataset

This repository generates a small 3D Tiles dataset for checking how a viewer handles **referenced models** and their per-feature rotation and scale properties. Each point refers to the same `models/axis.glb` asset, while the point's properties select one transform value to exercise.

## Generate the dataset

Requirements: Python 3.10 or newer and `pyproj`.

```powershell
python -m pip install pyproj
python generate_geojson.py
```

Run the command from the repository root. It writes these files there:

- `tileset.json` — the tileset entry point. Its content references `debug.geojson` and declares the `MAXAR_content_geojson` extension.
- `debug.geojson` — a FeatureCollection with 72 point features. The points form a grid around the configured center in `generate_geojson.py` (currently Stockton, California).
- `schema.json` — property definitions for the referenced model URI and the rotation and scale test properties.
- `models/axis.glb` — the shared model referenced by every feature. Keep this file at this relative path when moving or serving the generated dataset.

Open `tileset.json` in a 3D Tiles viewer or test harness that supports the dataset's `MAXAR_content_geojson` extension and the referenced-model property semantics. A viewer without that extension may load the tileset but will not interpret the GeoJSON features or model references as intended. Serve the files together while preserving their relative paths if the viewer loads them over HTTP.

## What the points test

The script creates one row of points for each of nine properties. Rows are spaced 5 metres apart eastward; values within a row are spaced from 0 to 35 metres northward. Each feature sets one property and refers to `models/axis.glb` through its `model` property. The schema supplies the other transform properties' defaults: zero rotation and unit scale.

| Feature property | Semantic | Values sampled |
| --- | --- | --- |
| `ROT_CCW_X`, `ROT_CCW_Y`, `ROT_CCW_Z` | Counter-clockwise rotation about the local ENU X, Y, or Z axis | 0° through 35° in 5° steps, stored in radians |
| `ROT_CW_X`, `ROT_CW_Y`, `ROT_CW_Z` | Clockwise rotation about the local ENU X, Y, or Z axis | 0° through 35° in 5° steps, stored in radians |
| `SCALE_X`, `SCALE_Y`, `SCALE_Z` | Scale along the local ENU X, Y, or Z direction | 0 through 1 in steps of 1/7 |

Use the rows to compare axis directions, rotation direction, angle units, and scale handling. The zero-scale sample is intentional and may make the referenced model invisible along that axis.

## Adjusting the test area

Edit `center_longitude` and `center_latitude` near the top of `generate_geojson.py` to move the grid. Coordinates are WGS 84; the script uses the corresponding UTM zone to apply the east/north metre offsets, then converts the points back to longitude and latitude. Regenerate the files after changing the center.

## Output details

The GeoJSON point coordinates currently contain longitude and latitude only. The generated GeoJSON schema declares point geometry with three dimensions, and the tileset region uses heights from 0 to 100 metres. If your consumer requires an explicit height coordinate, check that it accepts this generated representation or adapt the script for that consumer.

The tileset uses the `MAXAR_content_geojson` extension, with WFF-style tileset metadata. This is a focused debug fixture; its extension and metadata support must be available in the viewer or harness being tested.

# License

Public domain