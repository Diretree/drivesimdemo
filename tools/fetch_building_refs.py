#!/usr/bin/env python3
"""Собирает адресный инвентарь и сохраняет результаты поиска для ручной проверки."""

import argparse
import collections
import datetime
import html.parser
import json
import pathlib
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
CACHE = ROOT / "tools" / "ref_cache"
STREETS = {
    "бульвар Кулибина", "улица Свердлова", "Революционная улица",
    "улица Дзержинского", "Московский проспект",
}


class PageText(html.parser.HTMLParser):
    def __init__(self):
        super().__init__()
        self.parts = []
        self.links = []
        self.hidden = 0

    def handle_starttag(self, tag, attrs):
        if tag in ("script", "style", "noscript"):
            self.hidden += 1
        if tag == "a":
            href = dict(attrs).get("href", "")
            if href.startswith(("http://", "https://")):
                self.links.append(href)

    def handle_endtag(self, tag):
        if tag in ("script", "style", "noscript") and self.hidden:
            self.hidden -= 1

    def handle_data(self, data):
        if not self.hidden and data.strip():
            self.parts.append(" ".join(data.split()))


def write_catalog(buildings):
    general = "https://www.domreestr.ru/samarskaya-oblast/tolyatti/kulibina-b-r/"
    evidence = {
        "5": {"series": "II 57-05/Ю", "material": "панельные",
              "source": "https://openaddress.ru/houses/d96d2615-a188-46ad-b8e3-89b18a24584f"},
        "9": {"series": "1-464-Д", "material": "панельные",
              "source": "https://dompassport.ru/dom/tolyatti/kulibina-9/"},
        "10": {"series": "Э-93", "material": "кирпич",
               "source": "https://jkhdom.com/dom/samarskaya-oblast/tolyatti/7155874"},
        "12": {"series": "Э-93", "material": "кирпич",
               "source": "https://mkdbase.ru/mkd/63-samarskaya/g-tolyatti/b-r-kulibina/445032-obl-samarskaya-g-tolyatti-b-r-kulibina-d-12/"},
        "2А": {"series": "индивидуальный", "material": "панельные",
               "source": "https://dom.gogov.ru/houses/9006743"},
        "11": {"material": "панельные",
               "source": "https://openaddress.ru/houses/d9559296-5140-4e7e-b8dc-a33be8fde477"},
    }

    def unknown_fields():
        return {"archetype": None, "wall_primary_rgb": None, "wall_accent_rgb": None,
                "plinth_color": None, "roof_style": None, "balcony_pattern": None,
                "ground_floor": None, "signs": None}

    catalog = {
        "status": "draft_for_review",
        "note": "Цвета приблизительные. Типовые параметры являются предположением, а не данными фото конкретного дома; null означает неизвестно.",
        "buildings": {},
        "series_defaults": {
            "series_II_60_9fl": {
                "archetype": "panel_9", "wall_primary_rgb": [190, 190, 183],
                "wall_accent_rgb": [160, 163, 156], "plinth_color": [103, 105, 101],
                "roof_style": "flat_parapet", "balcony_pattern": "regular_mixed_glazing",
                "ground_floor": "residential_entrances_canopies", "signs": None,
                "provenance": "типовое предположение; название шаблона не подтверждает серию дома"},
            "series_panel_5fl": {
                "archetype": "panel_5", "wall_primary_rgb": [193, 194, 187],
                "wall_accent_rgb": [166, 168, 160], "plinth_color": [104, 106, 101],
                "roof_style": "flat_parapet", "balcony_pattern": "regular_mixed_glazing",
                "ground_floor": "residential_entrances_canopies", "signs": None,
                "provenance": "типовое предположение"},
            "series_brick_5fl": {
                "archetype": "brick_5", "wall_primary_rgb": [197, 181, 151],
                "wall_accent_rgb": [170, 143, 111], "plinth_color": [103, 99, 90],
                "roof_style": "flat_parapet", "balcony_pattern": "regular_mixed_glazing",
                "ground_floor": "residential_entrances_canopies", "signs": None,
                "provenance": "типовое предположение, только для зданий с подтверждённым кирпичом"},
            "retail_pavilion": {
                "archetype": "pavilion", "wall_primary_rgb": [202, 200, 190],
                "wall_accent_rgb": [137, 140, 136], "plinth_color": [92, 94, 91],
                "roof_style": "flat_or_low_pitch", "balcony_pattern": "none",
                "ground_floor": "storefront_canopy", "signs": None,
                "provenance": "типовое предположение"},
        },
    }
    index_path = ROOT / "tools/ref_cache/vsedomarossii_index.json"
    photo_index = json.loads(index_path.read_text(encoding="utf-8"))["matches"] if index_path.exists() else {}
    landmarks = {
        "125747319": {
            "archetype": "mall_glass", "wall_primary_rgb": [204, 207, 204],
            "wall_accent_rgb": [216, 102, 39], "plinth_color": [103, 105, 103],
            "roof_style": "flat_technical_roof", "balcony_pattern": "none",
            "ground_floor": "retail_entrances",
            "signs": [{"text": "ВОСХОД", "background_rgb": [204, 207, 204],
                       "letter_rgb": [222, 113, 46], "side": "street_facing",
                       "confidence": "видно на фото 2021 года"}]},
        "125747321": {
            "archetype": "pavilion", "wall_primary_rgb": [227, 226, 216],
            "wall_accent_rgb": [22, 126, 91], "plinth_color": [92, 91, 87],
            "roof_style": "flat_with_red_gabled_canopies", "balcony_pattern": "none",
            "ground_floor": "shopfronts_steps_canopies",
            "signs": [{"text": "ГАЛЕРЕЯ У ВОСХОДА", "background_rgb": None,
                       "letter_rgb": [163, 63, 54], "side": "street_facing",
                       "confidence": "по фото 2019 года, часть букв закрыта"},
                      {"text": "ПЕКАРНЯ ХЛЕББЕРИ", "background_rgb": [240, 196, 43],
                       "letter_rgb": [44, 35, 29], "side": "street_facing",
                       "confidence": "видно на фото 2019 года; актуальность не проверена"}]},
        "1497243679": {
            "archetype": "pavilion", "wall_primary_rgb": [190, 195, 183],
            "wall_accent_rgb": [28, 121, 84], "plinth_color": [91, 92, 86],
            "roof_style": "flat_with_red_gabled_canopies", "balcony_pattern": "none",
            "ground_floor": "shopfronts_steps_canopies", "signs": None},
        "168318222": {
            "archetype": "mall_glass", "wall_primary_rgb": [184, 190, 187],
            "wall_accent_rgb": [21, 127, 72], "plinth_color": [80, 83, 80],
            "roof_style": "flat_parapet", "balcony_pattern": "none",
            "ground_floor": "glazed_entrance",
            "signs": [{"text": "СБЕРБАНК", "background_rgb": [229, 232, 224],
                       "letter_rgb": [33, 99, 69], "side": "street_facing",
                       "confidence": "видно на фото 2020 года; актуальность не проверена"}]},
    }
    for building in buildings:
        key = str(building["id"])
        if key in catalog["buildings"]:
            catalog["buildings"][key]["contour_count"] += 1
            continue
        entry = unknown_fields()
        entry.update({"street": building.get("street"), "number": building.get("number"),
                      "osm_levels": building.get("levels"), "osm_kind": building.get("kind"),
                      "osm_name": building.get("name"), "contour_count": 1, "evidence": [],
                      "template": None, "treatment": "unclassified"})
        levels, kind = building.get("levels"), building.get("kind")
        if kind == "apartments" and levels in (5, 9) and not (
                building.get("material") == "brick" and levels == 9):
            brick = building.get("material") == "brick"
            entry["template"] = "series_brick_5fl" if brick and levels == 5 else (
                "series_panel_5fl" if levels == 5 else "series_II_60_9fl")
            entry["treatment"] = "assumed_typical"
        elif kind == "retail" and (levels is None or levels <= 2):
            entry["template"] = "retail_pavilion"
            entry["treatment"] = "assumed_typical"
        if key in photo_index:
            photo = photo_index[key]
            entry["evidence"].append({"source": photo["page_url"], "preview_url": photo["preview_url"],
                                      "copyright": "© ВсеДомаРоссии; https://vsedomarossii.ru/terms",
                                      "claim": "Карточка совпадает по улице и номеру; визуальная проверка не гарантируется."})
        if key in landmarks:
            entry.update(landmarks[key])
            entry["template"] = None
            entry["treatment"] = "photo_informed_approximation"
        if building.get("street") == "бульвар Кулибина":
            number = building.get("number")
            if number in {"2", "2А", "3", "5", "6А", "9", "10", "11", "12", "19"}:
                entry["evidence"].append({"source": general, "claim": "Адрес в перечне жилых домов; этажность сверять отдельно."})
            if number in evidence:
                entry["evidence"].append(evidence[number])
            if number == "6А":
                entry["template"] = None
                entry["treatment"] = "preserve_existing_facade"
                entry["evidence"].append({"source": "https://yandex.ru/maps/org/vash_dom/21539083999/",
                                          "claim": "Организация «Ваш дом» по адресу; вывеска не подтверждена."})
            photos = {
                "2": ("1825", "1825_24_480.webp", 2019),
                "2А": ("86605", "86605_18_480.webp", 2021),
                "3": ("1826", "1826_19_480.webp", 2021),
                "5": ("1827", "1827_27_480.webp", 2021),
                "6А": ("1828", "1828_15_480.webp", 2021),
                "9": ("1830", "1830_14_480.webp", 2021),
                "10": ("1831", "1831_21_480.webp", 2021),
                "11": ("1832", "1832_15_480.webp", 2021),
            }
            if number in photos:
                house, image, year = photos[number]
                entry["evidence"].append({
                    "source": f"https://samara.vsedomarossii.ru/en/house/{house}",
                    "preview_url": f"https://img.vsedomarossii.ru/photos/area_63/city_2474/street_1849/{image}",
                    "preview_cache": f"tools/ref_cache/vsedomarossii_{house}.webp",
                    "copyright": "© ВсеДомаРоссии; https://vsedomarossii.ru/terms",
                    "photo_year": year,
                    "claim": "Адресный обзор здания; цвета приблизительные."})
            if number == "2":
                entry.update({"template": None, "archetype": "brick_5",
                              "wall_primary_rgb": [144, 71, 48], "wall_accent_rgb": [190, 163, 140],
                              "plinth_color": None, "roof_style": "flat",
                              "balcony_pattern": "regular_mixed_glazing", "ground_floor": None,
                              "treatment": "photo_informed_approximation_material_unconfirmed"})
            if number == "10":
                entry.update({"archetype": "brick_tower_12", "wall_primary_rgb": [190, 160, 117],
                              "wall_accent_rgb": [220, 218, 202], "plinth_color": None,
                              "roof_style": "flat_technical_roof_green",
                              "balcony_pattern": "stacked_mixed_glazing",
                              "ground_floor": None, "treatment": "photo_informed_approximation"})
            if number == "12":
                entry.update({"archetype": "brick_tower_12", "wall_primary_rgb": [190, 160, 117],
                              "wall_accent_rgb": [220, 218, 202], "plinth_color": None,
                              "roof_style": "flat", "balcony_pattern": "stacked_mixed_glazing",
                              "ground_floor": None, "treatment": "assumed_similar_to_kulibina_10"})
            if number == "2А":
                entry.update({"archetype": "panel_tower_18", "wall_primary_rgb": [187, 184, 168],
                              "wall_accent_rgb": [208, 211, 183], "plinth_color": None,
                              "roof_style": "flat_technical_roof",
                              "balcony_pattern": "stacked_mixed_glazing", "ground_floor": None,
                              "treatment": "photo_informed_approximation"})
        catalog["buildings"][key] = entry
    target = ROOT / "assets/city/facades_catalog.json"
    target.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--limit", type=int, default=0, help="Ограничение числа запросов; 0 — все адреса")
    parser.add_argument("--delay", type=float, default=1.5)
    parser.add_argument("--catalog-only", action="store_true", help="Обновить черновик каталога без поиска")
    args = parser.parse_args()
    buildings = json.loads((ROOT / "assets/city/block.json").read_text(encoding="utf-8"))["buildings"]
    if args.catalog_only:
        write_catalog(buildings)
        return
    addresses = {}
    for building in buildings:
        street, number = building.get("street"), building.get("number")
        if street not in STREETS or not number:
            continue
        key = (street, number)
        addresses.setdefault(key, []).append(building["id"])
    CACHE.mkdir(parents=True, exist_ok=True)
    inventory = {
        "note": "Кандидаты по адресу, не подтверждение первой линии. ID может соответствовать нескольким контурам.",
        "addresses": [
            {"street": street, "number": number, "osm_ids": sorted(set(ids)), "contour_count": len(ids)}
            for (street, number), ids in sorted(addresses.items())
        ],
        "all_buildings_by_levels": dict(sorted(collections.Counter(
            str(b.get("levels", "unknown")) for b in buildings
        ).items())),
    }
    (CACHE / "inventory.json").write_text(json.dumps(inventory, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    entries = inventory["addresses"][:args.limit or None]
    for index, entry in enumerate(entries, 1):
        query = f"Тольятти {entry['street']} {entry['number']} дом фото фасад"
        url = "https://www.bing.com/search?" + urllib.parse.urlencode({"q": query, "count": 10})
        record = {"query": query, "search_url": url, "address": entry,
                  "retrieved_at": datetime.datetime.now(datetime.timezone.utc).isoformat()}
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 (compatible; facade-research/1.0)"})
            with urllib.request.urlopen(request, timeout=20) as response:
                body = response.read(2_000_000).decode("utf-8", errors="replace")
                record["http_status"] = response.status
            page = PageText()
            page.feed(body)
            record["search_text"] = "\n".join(page.parts)
            record["links"] = list(dict.fromkeys(page.links))
            record["status"] = "unreviewed"
        except (urllib.error.URLError, TimeoutError) as error:
            record["status"] = "fetch_error"
            record["error"] = str(error)
        file_name = f"{index:03d}.json"
        (CACHE / file_name).write_text(json.dumps(record, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"{index}/{len(entries)} {query}: {record['status']}", flush=True)
        if index < len(entries):
            time.sleep(max(args.delay, 0))


if __name__ == "__main__":
    main()
