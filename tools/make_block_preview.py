#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
make_block_preview.py — 2D-превью assets/city/block.json в SVG.

Быстрая сверка геометрии квартала с картой до 3D-загрузчика:
здания, зелёные зоны, бульвар, дорожки, скамейки в локальных метрах.
Север — вверх (z увеличивается вверх, в SVG координата y инвертируется).

Использование:
    python tools/make_block_preview.py [--in assets/city/block.json]
                                        [--out build/block-preview.svg]
"""

import argparse
import json
import os

SVG_W = 900
MARGIN = 30


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument("--in", dest="src", default=os.path.join("assets", "city", "block.json"))
    parser.add_argument("--out", dest="dst", default=os.path.join("build", "block-preview.svg"))
    args = parser.parse_args()

    with open(args.src, encoding="utf-8") as f:
        scene = json.load(f)

    # Габариты: объединяем все объекты.
    xs, zs = [], []

    def add_point(x, z):
        xs.append(x)
        zs.append(z)

    for b in scene["buildings"]:
        for x, z in b["footprint"]:
            add_point(x, z)
    for g in scene["greenAreas"]:
        for x, z in g["polygon"]:
            add_point(x, z)
    for line in scene["boulevards"] + scene["paths"]:
        for x, z in line["points"]:
            add_point(x, z)
    for p in scene["benches"]:
        add_point(p["x"], p["z"])

    min_x, max_x = min(xs), max(xs)
    min_z, max_z = min(zs), max(zs)
    span_x = max_x - min_x
    span_z = max_z - min_z
    scale = min(
        (SVG_W - 2 * MARGIN) / span_x,
        (SVG_W - 2 * MARGIN) / span_z,
    )
    height = int(span_z * scale + 2 * MARGIN)

    def tx(x):
        return MARGIN + (x - min_x) * scale

    def tz(z):
        # Север (большой z) — вверх: инвертируем y.
        return MARGIN + (max_z - z) * scale

    def poly_str(points):
        return " ".join("{:.1f},{:.1f}".format(tx(x), tz(z)) for x, z in points)

    parts = []
    parts.append(
        '<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
        'viewBox="0 0 {w} {h}">'.format(w=SVG_W, h=height)
    )
    parts.append('<rect width="{w}" height="{h}" fill="#f4f1ea"/>'.format(w=SVG_W, h=height))

    # Зелёные зоны.
    for g in scene["greenAreas"]:
        parts.append(
            '<polygon points="{p}" fill="#8fbf6a" stroke="#5a8f3c" stroke-width="1"/>'.format(
                p=poly_str(g["polygon"])
            )
        )

    # Здания.
    for b in scene["buildings"]:
        parts.append(
            '<polygon points="{p}" fill="#b0aca4" stroke="#6e6a63" stroke-width="0.6"/>'.format(
                p=poly_str(b["footprint"])
            )
        )

    # Дорожки.
    for line in scene["paths"]:
        parts.append(
            '<polyline points="{p}" fill="none" stroke="#c8c2b6" stroke-width="1.2"/>'.format(
                p=poly_str(line["points"])
            )
        )

    # Бульвар — толстая синяя линия.
    for line in scene["boulevards"]:
        parts.append(
            '<polyline points="{p}" fill="none" stroke="#2f6fb3" stroke-width="5" '
            'stroke-linecap="round"/>'.format(p=poly_str(line["points"]))
        )

    # Скамейки.
    for b in scene["benches"]:
        parts.append(
            '<circle cx="{x:.1f}" cy="{y:.1f}" r="2.5" fill="#c07a2a"/>'.format(
                x=tx(b["x"]), y=tz(b["z"])
            )
        )

    # Подпись источника (атрибуция ODbL).
    parts.append(
        '<text x="{x}" y="{y}" font-family="sans-serif" font-size="11" fill="#666">'
        'block preview — data (c) OpenStreetMap contributors (ODbL)</text>'.format(
            x=MARGIN, y=height - 10
        )
    )
    parts.append("</svg>")

    os.makedirs(os.path.dirname(args.dst), exist_ok=True)
    with open(args.dst, "w", encoding="utf-8") as f:
        f.write("\n".join(parts))
    print("preview saved: {} ({} buildings, {} green, {} paths, {} benches)".format(
        args.dst,
        len(scene["buildings"]),
        len(scene["greenAreas"]),
        len(scene["paths"]),
        len(scene["benches"]),
    ))


if __name__ == "__main__":
    main()