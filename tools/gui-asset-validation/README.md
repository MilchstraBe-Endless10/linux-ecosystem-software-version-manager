# GUI Asset QA CLI

Independent Qt 6 QImage-based asset quality assurance tool.

## Checks
- Pixel dimensions against expected spec.
- Alpha channel presence and edge transparency margins.
- Effective content bounds (non-transparent pixel bounding box).
- Source/license registration must be explicitly declared; never guessed.

## Build
```bash
cmake -S tools/gui-asset-validation -B /tmp/cosmos-gui-asset-validation-001 -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/cosmos-gui-asset-validation-001 --parallel 2
ctest --test-dir /tmp/cosmos-gui-asset-validation-001 --output-on-failure
```

## CLI
```bash
./gui_asset_qa --image path.png --width 4 --height 3 --require-alpha 1 \
  --source "V3.0 asset pack" --license internal --registered-by qa --registered 1
```

## CTest Integration Regression

## Manifest mode

```
gui_asset_qa --manifest <path> [--assets-root <dir>]
```

Consumes an approved `assets_manifest.json`, validates each declared asset's
dimensions (from `position_px`/`bbox_px`), file existence, and content bounds.
Alpha/transparent-border checks are only applied where the manifest explicitly
declares them; the manifest does not declare them, so they remain permissive.
Secondary/conceptual assets are reported as warnings (not pixel-identical to the
approved screenshot). Ambiguities about licensing remain limitations and are
not resolved by this tool.
