#!/usr/bin/env python3
"""Inspect a PNG's true dimensions and alpha; this script never edits it."""
import argparse
import json
import math
from pathlib import Path
from PIL import Image


def audit(path: Path, kind: str, target: tuple[int, int]) -> dict:
    if kind not in ("character", "background"):
        raise ValueError("kind must be character or background")
    with Image.open(path) as image:
        image.load()
        if image.format != "PNG":
            raise ValueError("reference image must be a PNG")
        width, height = image.size
        result = {
            "file_name": path.name,
            "kind": kind,
            "actual_pixels": [width, height],
            "comparison_target_pixels": list(target),
            "resolution_meets_target": width >= target[0] and height >= target[1],
            "mode": image.mode,
        }
        if kind == "character":
            if "A" not in image.getbands():
                result.update(alpha_present=False, transparent_fraction=0.0,
                              corner_transparent_fraction=0.0,
                              top_edge_transparent_fraction=0.0,
                              bottom_edge_transparent_fraction=0.0,
                              left_edge_transparent_fraction=0.0,
                              right_edge_transparent_fraction=0.0,
                              alpha_warning="Image has no alpha channel")
                return result
            alpha = image.getchannel("A")
            histogram = alpha.histogram()
            total = width * height
            transparent = sum(histogram[:9])
            opaque = sum(histogram[248:])
            corner_size = max(1, min(width, height, 24))
            boxes = (
                (0, 0, corner_size, corner_size),
                (width - corner_size, 0, width, corner_size),
                (0, height - corner_size, corner_size, height),
                (width - corner_size, height - corner_size, width, height),
            )
            corner_pixels = 4 * corner_size * corner_size
            corner_clear = sum(
                sum(alpha.crop(box).histogram()[:9]) for box in boxes
            ) / corner_pixels
            width_edge = max(1, width)
            height_edge = max(1, height)
            top_clear = sum(
                1 for x in range(width) if alpha.getpixel((x, 0)) <= 8
            ) / width_edge
            bottom_clear = sum(
                1 for x in range(width) if alpha.getpixel((x, height - 1)) <= 8
            ) / width_edge
            left_clear = sum(
                1 for y in range(height) if alpha.getpixel((0, y)) <= 8
            ) / height_edge
            right_clear = sum(
                1 for y in range(height) if alpha.getpixel((width - 1, y)) <= 8
            ) / height_edge
            warnings = []
            if transparent == 0:
                warnings.append("No transparent pixels: full opaque rectangle")
            if corner_clear < 0.75:
                warnings.append("Opaque corners may indicate a matte or a subject crop")
            low_edges = [
                name
                for name, fraction in (
                    ("top", top_clear),
                    ("bottom", bottom_clear),
                    ("left", left_clear),
                    ("right", right_clear),
                )
                if fraction < 0.5
            ]
            if low_edges:
                warnings.append(
                    "Low transparent fraction on edge: " + ", ".join(low_edges)
                )
            if width < target[0] or height < target[1]:
                warnings.append("Source smaller than configured comparison target")
            result.update(
                alpha_present=True,
                transparent_fraction=round(transparent / total, 5),
                opaque_fraction=round(opaque / total, 5),
                corner_transparent_fraction=round(corner_clear, 5),
                top_edge_transparent_fraction=round(top_clear, 5),
                bottom_edge_transparent_fraction=round(bottom_clear, 5),
                left_edge_transparent_fraction=round(left_clear, 5),
                right_edge_transparent_fraction=round(right_clear, 5),
                alpha_warning="; ".join(warnings) or None,
            )
        return result


def compare(reference: Path, actual: Path) -> dict:
    with Image.open(reference) as reference_image:
        reference_image.load()
        if reference_image.format != "PNG":
            raise ValueError("reference image must be a PNG")
        reference_rgb = reference_image.convert("RGB")
        reference_size = reference_image.size

    with Image.open(actual) as actual_image:
        actual_image.load()
        if actual_image.format != "PNG":
            raise ValueError("actual image must be a PNG")
        actual_rgb = actual_image.convert("RGB")
        actual_size = actual_image.size

    result = {
        "mode": "compare",
        "reference_file_name": reference.name,
        "actual_file_name": actual.name,
        "reference_pixels": list(reference_size),
        "actual_pixels": list(actual_size),
        "dimension_match": reference_size == actual_size,
    }
    if reference_size != actual_size:
        result["dimension_mismatch"] = (
            f"reference is {reference_size[0]}x{reference_size[1]}, "
            f"actual is {actual_size[0]}x{actual_size[1]}"
        )
        return result

    width, height = reference_size
    pixel_count = width * height
    sum_absolute = 0
    sum_squared = 0
    exact_pixels = 0
    near_exact_pixels = 0
    reference_bytes = reference_rgb.tobytes()
    actual_bytes = actual_rgb.tobytes()
    for offset in range(0, len(reference_bytes), 3):
        deltas = tuple(
            abs(reference_bytes[offset + channel] - actual_bytes[offset + channel])
            for channel in range(3)
        )
        max_delta = max(deltas)
        sum_absolute += sum(deltas)
        sum_squared += sum(delta * delta for delta in deltas)
        if max_delta == 0:
            exact_pixels += 1
        if max_delta <= 1:
            near_exact_pixels += 1

    channel_count = pixel_count * 3
    result.update(
        mean_absolute_rgb_error=round(sum_absolute / channel_count, 6),
        rmse=round(math.sqrt(sum_squared / channel_count), 6),
        exact_pixel_fraction=round(exact_pixels / pixel_count, 6),
        near_exact_pixel_fraction=round(near_exact_pixels / pixel_count, 6),
        exact_pixels=exact_pixels,
        near_exact_pixels=near_exact_pixels,
        pixel_count=pixel_count,
        near_exact_definition="maximum per-pixel RGB channel difference <= 1",
    )
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--compare", type=Path, default=None,
                        help="Actual PNG to compare pixel-for-pixel with file")
    parser.add_argument("--kind", choices=("character", "background"), default=None)
    parser.add_argument("--target", default="1672x941",
                        help="Comparison target, not a claim about 4K generation")
    args = parser.parse_args()
    try:
        if args.compare is not None:
            print(json.dumps(compare(args.file, args.compare), ensure_ascii=False,
                              indent=2))
            return 0
        if args.kind is None:
            raise ValueError("--kind is required unless --compare is used")
        width_text, height_text = args.target.lower().split("x")
        target = (int(width_text), int(height_text))
        if min(target) <= 0:
            raise ValueError("target dimensions must be positive")
        print(json.dumps(audit(args.file, args.kind, target), ensure_ascii=False,
                          indent=2))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
