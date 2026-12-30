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
        "status": "draft_incomplete_not_for_generation",
        "note": "Неизвестные параметры обозначены null; серия и организация не доказывают цвет или вывеску.",
        "buildings": {},
        "series_defaults": {name: unknown_fields() for name in (
            "series_II_60_9fl", "series_brick_5fl", "series_panel_5fl", "retail_pavilion")},
    }
    for building in buildings:
        key = str(building["id"])
        if key in catalog["buildings"]:
            catalog["buildings"][key]["contour_count"] += 1
            continue
        entry = unknown_fields()
        entry.update({"street": building.get("street"), "number": building.get("number"),
                      "osm_levels": building.get("levels"), "osm_kind": building.get("kind"),
                      "osm_name": building.get("name"), "contour_count": 1, "evidence": []})
        if building.get("street") == "бульвар Кулибина":
            number = building.get("number")
            if number in {"2", "2А", "3", "5", "6А", "9", "10", "11", "12", "19"}:
                entry["evidence"].append({"source": general, "claim": "Адрес в перечне жилых домов; этажность сверять отдельно."})
            if number in evidence:
                entry["evidence"].append(evidence[number])
            if number == "6А":
                entry["evidence"].append({"source": "https://yandex.ru/maps/org/vash_dom/21539083999/",
                                          "claim": "Организация «Ваш дом» по адресу; вывеска не подтверждена."})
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
