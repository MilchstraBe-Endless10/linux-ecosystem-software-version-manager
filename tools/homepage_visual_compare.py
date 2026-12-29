#!/usr/bin/env python3
"""Create reproducible, threshold-free PNG comparisons for the approved homepage.

This tool only reads the two input PNGs and creates a new private output directory.
It does not resize inputs, edit assets, or decide whether a visual comparison passes.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path


PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
REFERENCE_SIZE = (1672, 941)
BYTES_PER_PIXEL = 4


@dataclass(frozen=True)
class Image:
    width: int
    height: int
    rgba: bytes


REGIONS = {
    "01-sidebar-and-system-card": (0, 0, 262, 941),
    "02-title-and-central-scene": (262, 72, 878, 560),
    "03-top-search-and-status": (262, 0, 1410, 76),
    "04-selected-software-details": (1138, 82, 534, 550),
    "05-bottom-inventory-and-controls": (262, 637, 1410, 290),
    "06-cat-and-lower-scene": (350, 500, 390, 400),
}


def _paeth(left: int, above: int, upper_left: int) -> int:
    estimate = left + above - upper_left
    left_distance = abs(estimate - left)
    above_distance = abs(estimate - above)
    upper_left_distance = abs(estimate - upper_left)
    if left_distance <= above_distance and left_distance <= upper_left_distance:
        return left
    if above_distance <= upper_left_distance:
        return above
    return upper_left


def read_png(path: Path) -> Image:
    data = path.read_bytes()
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError(f"not a PNG file: {path}")

    offset = len(PNG_SIGNATURE)
    width = height = bit_depth = color_type = interlace = None
    compressed = bytearray()
    while offset < len(data):
        if offset + 12 > len(data):
            raise ValueError(f"truncated PNG chunk in {path}")
        length = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4 : offset + 8]
        start = offset + 8
        end = start + length
        if end + 4 > len(data):
            raise ValueError(f"truncated PNG payload in {path}")
        payload = data[start:end]
        expected_crc = struct.unpack_from(">I", data, end)[0]
        actual_crc = zlib.crc32(kind + payload) & 0xFFFFFFFF
        if actual_crc != expected_crc:
            raise ValueError(f"PNG CRC mismatch in {path}")
        if kind == b"IHDR":
            if length != 13:
                raise ValueError(f"invalid PNG header in {path}")
            width, height, bit_depth, color_type, compression, filtering, interlace = struct.unpack(
                ">IIBBBBB", payload
            )
            if compression != 0 or filtering != 0:
                raise ValueError(f"unsupported PNG compression/filter method in {path}")
        elif kind == b"IDAT":
            compressed.extend(payload)
        elif kind == b"IEND":
            break
        offset = end + 4

    if width is None or height is None or bit_depth is None or color_type is None:
        raise ValueError(f"missing PNG header in {path}")
    if width > REFERENCE_SIZE[0] or height > REFERENCE_SIZE[1]:
        raise ValueError(
            f"PNG exceeds the homepage comparison size limit of "
            f"{REFERENCE_SIZE[0]}x{REFERENCE_SIZE[1]}: {path} is {width}x{height}"
        )
    if bit_depth != 8 or color_type not in (2, 6) or interlace != 0:
        raise ValueError(
            f"unsupported PNG encoding in {path}: bit_depth={bit_depth}, "
            f"color_type={color_type}, interlace={interlace}"
        )

    source_bpp = 3 if color_type == 2 else 4
    stride = width * source_bpp
    raw = zlib.decompress(compressed)
    if len(raw) != height * (stride + 1):
        raise ValueError(f"unexpected decompressed PNG length in {path}")

    decoded = bytearray(height * stride)
    previous = bytearray(stride)
    for y in range(height):
        row_start = y * (stride + 1)
        filter_type = raw[row_start]
        source = raw[row_start + 1 : row_start + 1 + stride]
        row = bytearray(stride)
        for x, value in enumerate(source):
            left = row[x - source_bpp] if x >= source_bpp else 0
            above = previous[x]
            upper_left = previous[x - source_bpp] if x >= source_bpp else 0
            if filter_type == 0:
                predictor = 0
            elif filter_type == 1:
                predictor = left
            elif filter_type == 2:
                predictor = above
            elif filter_type == 3:
                predictor = (left + above) // 2
            elif filter_type == 4:
                predictor = _paeth(left, above, upper_left)
            else:
                raise ValueError(f"unsupported PNG row filter {filter_type} in {path}")
            row[x] = (value + predictor) & 0xFF
        decoded[y * stride : (y + 1) * stride] = row
        previous = row

    if color_type == 6:
        return Image(width, height, bytes(decoded))

    rgba = bytearray(width * height * BYTES_PER_PIXEL)
    for pixel in range(width * height):
        source = pixel * 3
        target = pixel * 4
        rgba[target : target + 3] = decoded[source : source + 3]
        rgba[target + 3] = 255
    return Image(width, height, bytes(rgba))


def _chunk(kind: bytes, payload: bytes) -> bytes:
    return (
        struct.pack(">I", len(payload))
        + kind
        + payload
        + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)
    )


def write_png(path: Path, image: Image) -> None:
    expected = image.width * image.height * BYTES_PER_PIXEL
    if len(image.rgba) != expected:
        raise ValueError("invalid RGBA buffer length")
    scanlines = bytearray()
    stride = image.width * BYTES_PER_PIXEL
    for y in range(image.height):
        scanlines.append(0)
        scanlines.extend(image.rgba[y * stride : (y + 1) * stride])
    body = bytearray(PNG_SIGNATURE)
    body.extend(_chunk(b"IHDR", struct.pack(">IIBBBBB", image.width, image.height, 8, 6, 0, 0, 0)))
    body.extend(_chunk(b"IDAT", zlib.compress(scanlines, level=6)))
    body.extend(_chunk(b"IEND", b""))
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(body)
    except Exception:
        try:
            path.unlink()
        except OSError:
            pass
        raise


def crop(image: Image, rect: tuple[int, int, int, int]) -> Image:
    x, y, width, height = rect
    if x < 0 or y < 0 or width <= 0 or height <= 0:
        raise ValueError(f"invalid crop rectangle: {rect}")
    if x + width > image.width or y + height > image.height:
        raise ValueError(f"crop rectangle outside image: {rect}")
    source_stride = image.width * BYTES_PER_PIXEL
    crop_stride = width * BYTES_PER_PIXEL
    output = bytearray(height * crop_stride)
    for row in range(height):
        start = (y + row) * source_stride + x * BYTES_PER_PIXEL
        output[row * crop_stride : (row + 1) * crop_stride] = image.rgba[start : start + crop_stride]
    return Image(width, height, bytes(output))


def side_by_side(left: Image, right: Image) -> Image:
    width = left.width + right.width
    output = bytearray(width * left.height * BYTES_PER_PIXEL)
    row_bytes = left.width * BYTES_PER_PIXEL
    output_stride = width * BYTES_PER_PIXEL
    for y in range(left.height):
        target = y * output_stride
        source = y * row_bytes
        output[target : target + row_bytes] = left.rgba[source : source + row_bytes]
        output[target + row_bytes : target + output_stride] = right.rgba[source : source + row_bytes]
    return Image(width, left.height, bytes(output))


def blend_and_diff(reference: Image, current: Image) -> tuple[Image, Image, dict[str, float]]:
    overlay = bytearray(len(reference.rgba))
    difference = bytearray(len(reference.rgba))
    rgb_absolute_sum = 0
    changed_pixels = 0
    total_pixels = reference.width * reference.height
    for pixel in range(total_pixels):
        base = pixel * BYTES_PER_PIXEL
        changed = False
        for channel in range(3):
            first = reference.rgba[base + channel]
            second = current.rgba[base + channel]
            delta = abs(first - second)
            rgb_absolute_sum += delta
            overlay[base + channel] = (first + second) // 2
            difference[base + channel] = min(255, delta * 4)
            changed = changed or delta != 0
        overlay[base + 3] = 255
        difference[base + 3] = 255
        changed_pixels += int(changed)
    metrics = {
        "mean_absolute_rgb_channel_difference": rgb_absolute_sum / (total_pixels * 3),
        "pixels_with_any_rgb_difference": changed_pixels,
        "pixel_difference_ratio": changed_pixels / total_pixels,
    }
    return Image(reference.width, reference.height, bytes(overlay)), Image(reference.width, reference.height, bytes(difference)), metrics


def create_output_dir(path: Path) -> None:
    path.mkdir(mode=0o700, parents=False, exist_ok=False)
    os.chmod(path, 0o700)


def compare(reference_path: Path, current_path: Path, output_path: Path) -> dict[str, object]:
    reference = read_png(reference_path)
    current = read_png(current_path)
    if (reference.width, reference.height) != REFERENCE_SIZE:
        raise ValueError(f"approved reference must be {REFERENCE_SIZE[0]}x{REFERENCE_SIZE[1]}")
    if (current.width, current.height) != (reference.width, reference.height):
        raise ValueError(
            f"image dimensions differ; refusing resize: reference={reference.width}x{reference.height}, "
            f"current={current.width}x{current.height}"
        )
    create_output_dir(output_path)
    overlay, difference, metrics = blend_and_diff(reference, current)
    write_png(output_path / "side-by-side.png", side_by_side(reference, current))
    write_png(output_path / "overlay-50-50.png", overlay)
    write_png(output_path / "pixel-difference-4x.png", difference)

    region_metrics: dict[str, dict[str, float]] = {}
    regions_dir = output_path / "regions"
    regions_dir.mkdir(mode=0o700)
    os.chmod(regions_dir, 0o700)
    for name, rect in REGIONS.items():
        ref_crop = crop(reference, rect)
        current_crop = crop(current, rect)
        region_overlay, region_difference, local_metrics = blend_and_diff(ref_crop, current_crop)
        write_png(regions_dir / f"{name}-approved.png", ref_crop)
        write_png(regions_dir / f"{name}-current.png", current_crop)
        write_png(regions_dir / f"{name}-overlay.png", region_overlay)
        write_png(regions_dir / f"{name}-difference-4x.png", region_difference)
        region_metrics[name] = {**local_metrics, "rect": list(rect)}

    result: dict[str, object] = {
        "reference": str(reference_path),
        "reference_sha256": hashlib.sha256(reference_path.read_bytes()).hexdigest(),
        "current": str(current_path),
        "current_sha256": hashlib.sha256(current_path.read_bytes()).hexdigest(),
        "dimensions": {"width": reference.width, "height": reference.height},
        "comparison_policy": "no resizing; no aggregate pass threshold; region crops are diagnostic",
        "whole_image": metrics,
        "regions": region_metrics,
        "outputs": [
            "side-by-side.png",
            "overlay-50-50.png",
            "pixel-difference-4x.png",
            "regions/",
        ],
    }
    metrics_path = output_path / "metrics.json"
    fd = os.open(metrics_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as stream:
        json.dump(result, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("approved_reference", type=Path)
    parser.add_argument("current_render", type=Path)
    parser.add_argument("new_output_dir", type=Path)
    args = parser.parse_args()
    try:
        metrics = compare(args.approved_reference, args.current_render, args.new_output_dir)
    except (OSError, ValueError, zlib.error) as error:
        print(f"homepage_visual_compare: {error}", file=sys.stderr)
        return 2
    print(json.dumps(metrics, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
