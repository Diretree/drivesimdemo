#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
osm_to_block.py — конвертер данных OpenStreetMap в формат сцены города.

Загружает через Overpass API данные квартала Автозаводского района Тольятти
и записывает assets/city/block.json в локальных метрах.

Границы квартала (осевые линии улиц, WGS84):
    запад   — Московский проспект   (долгота ~ 49.2625)
    восток  — Революционная улица   (долгота ~ 49.2773)
    юг      — улица Свердлова       (широта  ~ 53.5299)
    север    — улица Дзержинского    (широта  ~ 53.5387)

Система координат результата (та же, что в движке):
    x — восток, y — вверх, z — север; 1 единица = 1 метр.
    Начало (0, 0) — центр квартала (ORIGIN_LAT, ORIGIN_LON).
    Проекция равнопромежуточная (equirectangular): для масштаба ~1 км
    погрешность порядка 1 м на километр, чего достаточно.

Замечания:
    * Футпринты зданий хранятся как списки точек [[x, z], ...];
      кольцо подразумевается замкнутым (последняя точка != первой).
    * Ломаные (бульвар, дорожки) обрезаются по границам квартала:
      фрагменты за пределами отбрасываются; разрезанная ломаная даёт
      несколько записей с полями part/parts.
    * Для Кулибина, 6А учитываются оба контура и арки; для остальных
      multipolygon-зданий берётся кольцо outer с наибольшей площадью;
      отверстия (courtyards) пока игнорируются.
    * Деревьев в OSM на этом участке нет — зелень расставляем вручную позже.

Источник данных: OpenStreetMap contributors, https://www.openstreetmap.org/
Лицензия: ODbL 1.0, https://www.openstreetmap.org/copyright
Атрибуция «© OpenStreetMap contributors» обязательна в игре и документации.

Использование:
    python tools/osm_to_block.py [--out PATH] [--raw PATH]
"""

import argparse
import json
import math
import os
import shutil
import sys
import urllib.parse
import urllib.request
from datetime import date

# --- Конфигурация квартала (WGS84) ------------------------------------------

ORIGIN_LAT = 53.5342  # центр квартала — начало локальных координат
ORIGIN_LON = 49.2695

# Границы квартала по осевым линиям улиц; используются для отсечения
# зданий и объектов, выступающих за пределы района.
BLOCK_SOUTH_LAT = 53.5299  # улица Свердлова
BLOCK_NORTH_LAT = 53.5387  # улица Дзержинского
BLOCK_WEST_LON = 49.2625   # Московский проспект
BLOCK_EAST_LON = 49.2773   # Революционная улица

# Окно выборки Overpass с запасом на границы (south, west, north, east).
EXTRACT_BBOX = (53.5285, 49.2600, 53.5400, 49.2790)

# Константы для equirectangular-аппроксимации (достаточно для ~1 км).
M_PER_DEG_LAT = 110574.0
M_PER_DEG_LON = 111320.0  # умножается на cos(широты)

# Высота здания по умолчанию, если в OSM нет тегов height/building:levels
# (5 этажей × 3 м — типичная панельная высотка Автозаводского района).
DEFAULT_BUILDING_HEIGHT = 15.0
LEVEL_HEIGHT = 3.0  # средняя этажность (м) для building:levels

OVERPASS_URL = "https://overpass-api.de/api/interpreter"
USER_AGENT = "DrivingSimProject/0.1 (educational DX11 driving simulator)"

# --- Запрос ------------------------------------------------------------------


def build_query():
    """Overpass QL: здания, зелёные зоны, дорожки, бульвар, скамейки, деревья."""
    s, w, n, e = EXTRACT_BBOX
    bbox = "{},{},{},{}".format(s, w, n, e)
    return (
        "[out:json][timeout:120];\n"
        "(\n"
        '  way["building"]({b});\n'
        '  relation["building"]({b});\n'
        '  way["leisure"~"^(park|garden|recreation_ground|bandstand)$"]({b});\n'
        '  way["highway"~"^(footway|path|pedestrian|steps)$"]({b});\n'
        '  way["highway"~"^(primary|secondary|tertiary|residential|unclassified|living_street|service|primary_link|secondary_link|tertiary_link|trunk|trunk_link)$"](53.5280,49.2590,53.5405,49.2805);\n'
        '  node["highway"="traffic_signals"](53.5280,49.2590,53.5405,49.2805);\n'
        '  node["amenity"="bench"]({b});\n'
        '  node["natural"="tree"]({b});\n'
        '  node["entrance"]({b});\n'
        '  node["addr:flats"]({b});\n'
        '  nwr["shop"]({b});\n'
        '  nwr["amenity"]({b});\n'
        '  node["highway"="street_lamp"]({b});\n'
        '  way["barrier"="fence"]({b});\n'
        '  way["leisure"~"^(playground|pitch)$"]({b});\n'
        '  relation["leisure"~"^(playground|pitch)$"]({b});\n'
        ");\n"
        "out geom;\n"
    ).format(b=bbox)


def fetch_overpass(query):
    data = urllib.parse.urlencode({"data": query}).encode("utf-8")
    req = urllib.request.Request(
        OVERPASS_URL, data=data, headers={"User-Agent": USER_AGENT}
    )
    with urllib.request.urlopen(req, timeout=180) as resp:
        return json.loads(resp.read().decode("utf-8"))


# --- Проекция и геометрия ----------------------------------------------------


def project(lat, lon):
    """WGS84 (градусы) -> локальные метры (x=восток, z=север)."""
    x = (lon - ORIGIN_LON) * M_PER_DEG_LON * math.cos(math.radians(ORIGIN_LAT))
    z = (lat - ORIGIN_LAT) * M_PER_DEG_LAT
    return x, z


def project_ring(ring):
    """Кольцо/линия в градусах -> список [x, z] в метрах, округление 1 см."""
    out = []
    for lat, lon in ring:
        x, z = project(lat, lon)
        out.append([round(x, 2), round(z, 2)])
    return out


def clean_ring(points):
    """Убрать повторяющиеся подряд точки (кольцо остаётся незамкнутым)."""
    ring = []
    for p in points:
        if not ring or ring[-1] != p:
            ring.append(p)
    if len(ring) > 1 and ring[0] == ring[-1]:
        ring.pop()
    return ring


def ring_area(ring):
    """Площадь кольца по формуле шнуровки (в кв. градусах — только для сравнения)."""
    area = 0.0
    n = len(ring)
    for i in range(n):
        lat1, lon1 = ring[i]
        lat2, lon2 = ring[(i + 1) % n]
        area += lat1 * lon2 - lat2 * lon1
    return abs(area) / 2.0


def footprint_from_way(el):
    geom = el.get("geometry") or []
    return clean_ring([(g["lat"], g["lon"]) for g in geom])


def footprint_from_relation(el):
    """Multipolygon: outer-кольцо с наибольшей площадью; holes игнорируем."""
    best, best_area = [], -1.0
    for member in el.get("members", []):
        if member.get("role") not in ("outer", "", None):
            continue
        geom = member.get("geometry") or []
        ring = clean_ring([(g["lat"], g["lon"]) for g in geom])
        area = ring_area(ring)
        if area > best_area:
            best_area, best = area, ring
    return best


PASSAGES = {416794376, 416796087}  # арки Кулибина, 6А
PASSAGE_WIDTH = 6.2  # оценка, по 60 см отступа от проезда шириной 5 м


def courtyard_wings(el):
    """Два крыла между арками. OSM разбивает контуры на узлах въезда."""
    ways = {m["ref"]: project_ring([(p["lat"], p["lon"]) for p in m["geometry"]])
            for m in el["members"] if m["type"] == "way"}
    for parts in ((131324671, 416794379, 416796092, 416794373),
                  (416796094, None, 131324672, None)):
        outer, extra, inner, more = parts
        ring = ways[outer] + (ways[extra][1:] if extra else [])
        ring += ways[inner] + (ways[more][1:] if more else [])
        if len(ring) != 8:
            raise ValueError("изменились узлы арок Кулибина, 6А")
        for i, j in ((0, 1), (3, 2), (4, 5), (7, 6)):
            a, b = ring[i], ring[j]
            t = PASSAGE_WIDTH / (2 * math.dist(a, b))
            ring[i] = [round(x + (y-x)*t, 2) for x, y in zip(a, b)]
        yield ring


# --- Отбор объектов ----------------------------------------------------------


def in_block(lat, lon):
    return (
        BLOCK_SOUTH_LAT <= lat <= BLOCK_NORTH_LAT
        and BLOCK_WEST_LON <= lon <= BLOCK_EAST_LON
    )


def centroid(ring):
    n = len(ring)
    return sum(p[0] for p in ring) / n, sum(p[1] for p in ring) / n


def centroid_in_block(ring):
    return bool(ring) and in_block(*centroid(ring))


def building_height(tags):
    """Высота в метрах из тегов OSM; None, если не задана."""
    height = tags.get("height")
    if height:
        try:
            return float(str(height).replace("m", "").strip())
        except ValueError:
            pass
    levels = tags.get("building:levels")
    if levels:
        try:
            return float(levels) * LEVEL_HEIGHT
        except ValueError:
            pass
    return None


# --- Извлечение слоёв -------------------------------------------------------


def extract_buildings(elements):
    result = []
    for el in elements:
        tags = el.get("tags", {})
        if "building" not in tags:
            continue  # в выборке также дорожки, парки и бульвар — их отбрасываем
        if el["type"] == "way":
            ring = footprint_from_way(el)
        elif el["type"] == "relation":
            ring = footprint_from_relation(el)
        else:
            continue
        if len(ring) < 3 or not centroid_in_block(ring):
            continue
        entry = {
            "id": el["id"],
            "footprint": project_ring(ring),
            "height": building_height(tags),
            "kind": tags.get("building", "yes"),
        }
        if tags.get("name"):
            entry["name"] = tags["name"]
        for key, field in (("building:material", "material"), ("design:ref", "series"),
                           ("roof:shape", "roof"), ("addr:street", "street"),
                           ("addr:housenumber", "number")):
            if key in tags:
                entry[field] = tags[key]
        levels = tags.get("building:levels")
        if levels:
            try:
                entry["levels"] = int(float(levels))
            except ValueError:
                pass
        if el["type"] == "relation" and el["id"] == 1764948:
            for wing in courtyard_wings(el):
                result.append({**entry, "footprint": wing})
        else:
            result.append(entry)
    return result


def extract_polygons(elements, match_tag, match_values):
    """Полигоны (парки, скверы) с фильтром по тегу и границам квартала."""
    result = []
    for el in elements:
        tags = el.get("tags", {})
        if el["type"] != "way":
            continue
        value = tags.get(match_tag)
        if value not in match_values:
            continue
        ring = footprint_from_way(el)
        if len(ring) < 3 or not centroid_in_block(ring):
            continue
        entry = {
            "id": el["id"],
            "kind": value,
            "polygon": project_ring(ring),
        }
        if tags.get("name"):
            entry["name"] = tags["name"]
        result.append(entry)
    return result


def clip_runs_to_block(pts):
    """Разбить ломаную на максимальные непрерывные фрагменты внутри квартала.

    Точки за границей отбрасываются: тротуары, пересекающие улицы,
    обрезаются по краю квартала, а не тянутся за его пределы.
    """
    runs, cur = [], []
    for p in pts:
        if in_block(p[0], p[1]):
            cur.append(p)
        else:
            if len(cur) >= 2:
                runs.append(cur)
            cur = []
    if len(cur) >= 2:
        runs.append(cur)
    return runs


def extract_polylines(elements, match=None):
    """Ломаные: бульвар и дорожки. match — функция(tags)->bool или None."""
    result = []
    for el in elements:
        if el["type"] != "way":
            continue
        tags = el.get("tags", {})
        if match is not None and not match(tags):
            continue
        geom = el.get("geometry") or []
        pts = clean_ring([(g["lat"], g["lon"]) for g in geom])
        if len(pts) < 2:
            continue
        runs = clip_runs_to_block(pts)
        for i, run in enumerate(runs):
            entry = {"id": el["id"], "points": project_ring(run)}
            if tags.get("name"):
                entry["name"] = tags["name"]
            entry["kind"] = tags.get("highway", "")
            if len(runs) > 1:
                entry["part"] = i
                entry["parts"] = len(runs)
            result.append(entry)
    return result


def extract_points(elements, match_tag, match_value):
    result = []
    for el in elements:
        if el["type"] != "node":
            continue
        tags = el.get("tags", {})
        if tags.get(match_tag) != match_value:
            continue
        lat, lon = el.get("lat"), el.get("lon")
        if lat is None or not in_block(lat, lon):
            continue
        x, z = project(lat, lon)
        entry = {"id": el["id"], "x": round(x, 2), "z": round(z, 2)}
        if tags.get("name"):
            entry["name"] = tags["name"]
        result.append(entry)
    return result


def extract_micro_objects(elements):
    """Сохраняем исходные OSM-теги и геометрию, не выдумывая привязку к дому."""
    groups = {key: [] for key in ("entrances", "businesses", "streetFurniture",
                                   "fences", "recreation", "parking")}
    for el in elements:
        tags = el.get("tags", {})
        kind = el.get("type")
        selected = []
        if kind == "node" and ("entrance" in tags or "addr:flats" in tags):
            selected.append("entrances")
        if "shop" in tags or ("amenity" in tags and tags.get("name")):
            selected.append("businesses")
        if kind == "node" and (tags.get("amenity") in ("bench", "waste_basket") or
                               tags.get("highway") == "street_lamp"):
            selected.append("streetFurniture")
        if kind == "way" and tags.get("barrier") == "fence":
            selected.append("fences")
        if tags.get("leisure") in ("playground", "pitch"):
            selected.append("recreation")
        if tags.get("amenity") == "parking":
            selected.append("parking")
        if not selected:
            continue
        if kind == "node":
            if "lat" not in el or "lon" not in el or not in_block(el["lat"], el["lon"]):
                continue
            x, z = project(el["lat"], el["lon"])
            geometry = {"x": round(x, 2), "z": round(z, 2)}
        else:
            ring = footprint_from_way(el) if kind == "way" else footprint_from_relation(el)
            if not ring or not centroid_in_block(ring):
                continue
            geometry = {"points": project_ring(ring)}
        entry = {"id": el["id"], "osmType": kind, **geometry, "tags": tags}
        for group in selected:
            groups[group].append(entry)
    return groups


# --- Сборка результата -------------------------------------------------------


def compute_bounds(buildings, greens, boulevards, paths, benches, trees):
    xs, zs = [], []
    for b in buildings:
        for x, z in b["footprint"]:
            xs.append(x)
            zs.append(z)
    for g in greens:
        for x, z in g["polygon"]:
            xs.append(x)
            zs.append(z)
    for line in boulevards + paths:
        for x, z in line["points"]:
            xs.append(x)
            zs.append(z)
    for p in benches + trees:
        xs.append(p["x"])
        zs.append(p["z"])
    if not xs:
        return None
    return {
        "minX": round(min(xs), 2),
        "maxX": round(max(xs), 2),
        "minZ": round(min(zs), 2),
        "maxZ": round(max(zs), 2),
    }


# Оси квартала повёрнуты на 8,35°. Оставляем место для кольца на юго-западе
# и коротких продолжений дорог за перекрёстками (до ограждения).
COS, SIN = math.cos(0.146), math.sin(0.146)
LIMITS = ((-540, 595), (-553, 540))


def local(p):
    x, z = p
    return COS*x - SIN*z, SIN*x + COS*z


def boundary():
    (w, e), (s, n) = LIMITS
    return [[round(COS*u + SIN*v, 2), round(-SIN*u + COS*v, 2)]
            for u, v in [(w, s), (e, s), (e, n), (w, n)]]


def clipped(a, b):
    """Интервал параметра отрезка внутри обеих пар границ карты."""
    begin, end = 0., 1.
    for x, y, (lo, hi) in zip(local(a), local(b), LIMITS):
        if x == y:
            if not lo <= x <= hi:
                return None
            continue
        t0, t1 = sorted(((lo-x)/(y-x), (hi-x)/(y-x)))
        begin, end = max(begin, t0), min(end, t1)
    if begin >= end:
        return None
    return [[round(x + (y-x)*t, 2) for x, y in zip(a, b)] for t in (begin, end)]


def extract_roads(elements):
    signals = {el["id"] for el in elements if el["type"] == "node"
               and el.get("tags", {}).get("highway") == "traffic_signals"}
    roads, approaches = [], []
    for el in elements:
        tags = el.get("tags", {})
        kind = tags.get("highway")
        if el["type"] != "way" or kind not in ("primary", "secondary", "residential",
                                               "service", "unclassified", "living_street"):
            continue
        if tags.get("name") == "бульвар Кулибина" or tags.get("access") in ("private", "no"):
            continue
        if tags.get("service") == "emergency_access":
            continue
        points = project_ring([(p["lat"], p["lon"]) for p in el["geometry"]])
        major = kind in ("primary", "secondary", "unclassified")
        if not major and not any(-465 < u < 522 and -481 < v < 505 for u, v in map(local, points)):
            continue
        one_way = tags.get("oneway") == "yes"
        # Ширина оценочная, если отсутствует тег. На разделённых улицах
        # каждая линия OSM задаёт отдельную проезжую часть.
        lanes = int(tags.get("lanes", 3 if kind == "primary" and one_way else 2)) if major else 0
        width = lanes * 3.5 if major else (5.0 if kind == "service" else 6.5)
        try:
            width = max(3., min(18., float(tags.get("width", width))))
        except ValueError:
            pass
        run = []
        for i, (a, b) in enumerate(zip(points, points[1:])):
            segment = clipped(a, b)
            if not segment or segment[0] == segment[1]:
                continue
            start, end = segment
            if not run or run[-1] != start:
                run = [start]
                roads.append(dict(id=el["id"], kind=kind, name=tags.get("name", ""),
                                  width=width, lanes=lanes, oneWay=one_way, points=run))
                if el["id"] in PASSAGES:
                    roads[-1]["passageWidth"] = PASSAGE_WIDTH
            run.append(end)
            if not major:
                continue
            for node, p, q in [(el["nodes"][i+1], b, a), (el["nodes"][i], a, b)]:
                if node not in signals or p not in segment or (one_way and p == a):
                    continue
                # На Дзержинского несколько узлов одного перекрёстка.
                # Внутренние перемычки не получают собственных стоп-линий.
                if el["id"] == 770690861:
                    continue
                dx, dz = p[0]-q[0], p[1]-q[1]
                length = math.hypot(dx, dz)
                _, v = local(p)
                junction = v > 490
                # На юго-востоке сигнал отмечен с обеих сторон узла.
                # Берём только подъезды к перекрёстку.
                if (node == 6915901405 and dz > 0) or (node == 6915901403 and dz < 0):
                    continue
                if not junction and not one_way and kind == "secondary" and abs(dx) > abs(dz):
                    # Средняя проезжая часть Свердлова: по сигналу на каждом подходе.
                    if (node in (12959838893, 6915901407, 2505399982)) != (dx > 0):
                        continue
                approaches.append(dict(id=node, point=p, direction=[round(dx/length, 6), round(dz/length, 6)],
                                       width=width, oneWay=one_way, setback=14 if junction else 3,
                                       transverse=abs(dz) > abs(dx)))
    return roads, approaches


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument(
        "--out",
        default=os.path.join("assets", "city", "block.json"),
        help="путь выходного JSON (по умолчанию assets/city/block.json)",
    )
    parser.add_argument(
        "--raw",
        default=None,
        help="если задано, сохранить сырой ответ Overpass по этому пути",
    )
    parser.add_argument("--input", nargs="+", help="сохранённые ответы Overpass вместо сетевого запроса")
    args = parser.parse_args()

    if args.input:
        unique = {}
        for path in args.input:
            with open(path, encoding="utf-8") as f:
                for el in json.load(f)["elements"]:
                    unique[el["type"], el["id"]] = el
        data = {"elements": list(unique.values())}
    else:
        try:
            data = fetch_overpass(build_query())
        except (OSError, ValueError) as exc:
            fallback = os.path.join("assets", "city", "block.json")
            if not os.path.isfile(fallback):
                raise
            if os.path.abspath(args.out) != os.path.abspath(fallback):
                os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
                shutil.copyfile(fallback, args.out)
            print("WARNING: Overpass unavailable ({}); existing city data retained".format(exc),
                  file=sys.stderr)
            return
    elements = data.get("elements", [])
    print("  received {} elements".format(len(elements)))

    if args.raw:
        with open(args.raw, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False)
        print("  raw response saved to {}".format(args.raw))

    buildings = extract_buildings(elements)
    greens = extract_polygons(
        elements, "leisure", {"park", "garden", "recreation_ground", "bandstand"}
    )
    boulevards = extract_polylines(
        elements, match=lambda t: t.get("name") == "бульвар Кулибина"
    )
    paths = extract_polylines(
        elements,
        match=lambda t: t.get("highway") in ("footway", "path", "pedestrian", "steps"),
    )
    benches = extract_points(elements, "amenity", "bench")
    trees = extract_points(elements, "natural", "tree")
    roads, signals = extract_roads(elements)
    micro_objects = extract_micro_objects(elements)
    if not roads or not signals:
        parser.error("нужны данные автомобильных дорог и светофоров")

    scene = {
        "meta": {
            "format": "dsim-city-block",
            "version": 1,
            "source": "OpenStreetMap",
            "copyright": "© OpenStreetMap contributors",
            "license": "ODbL-1.0",
            "sourceUrl": "https://www.openstreetmap.org/",
            "generator": "tools/osm_to_block.py",
            "generatedAt": date.today().isoformat(),
            "units": "meters",
            "axes": "x=east, y=up, z=north (left-handed, DX11 convention)",
            "origin": {"lat": ORIGIN_LAT, "lon": ORIGIN_LON},
            "bounds": compute_bounds(buildings, greens, boulevards, paths, benches, trees),
            "defaultBuildingHeight": DEFAULT_BUILDING_HEIGHT,
        },
        "buildings": buildings,
        "greenAreas": greens,
        "boulevards": boulevards,
        "paths": paths,
        "benches": benches,
        "trees": trees,
        "boundary": boundary(),
        "roads": roads,
        "signals": signals,
        **micro_objects,
    }

    out_path = args.out
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(scene, f, ensure_ascii=False, indent=1)

    # --- Сводка (ASCII, чтобы не зависеть от кодировки консоли) ---
    with_height = sum(1 for b in buildings if b["height"] is not None)
    print("")
    print("=== Summary: {} ===".format(out_path))
    print("  buildings : {} (with height/levels: {})".format(len(buildings), with_height))
    print("  greenAreas: {}".format(len(greens)))
    for b in boulevards:
        pts = b["points"]  # уже в метрах
        length = sum(
            math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1])
            for i in range(len(pts) - 1)
        )
        print(
            "  boulevard : '{}' {} points, length ~{:.0f} m".format(
                b.get("name", "?"), len(b["points"]), length
            )
        )
    print("  paths     : {} fragments ({} ways)".format(
        len(paths), len({p["id"] for p in paths})))
    print("  benches   : {}".format(len(benches)))
    print("  trees     : {} (OSM has none here - place manually later)".format(len(trees)))
    for key, items in micro_objects.items():
        print("  {:10s}: {}".format(key, len(items)))
    bounds = scene["meta"]["bounds"]
    if bounds:
        print(
            "  bounds    : x[{:.0f}, {:.0f}] z[{:.0f}, {:.0f}] m".format(
                bounds["minX"], bounds["maxX"], bounds["minZ"], bounds["maxZ"]
            )
        )


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:  # сеть/парсинг — понятное сообщение и код возврата
        print("ERROR: {}".format(exc), file=sys.stderr)
        sys.exit(1)
