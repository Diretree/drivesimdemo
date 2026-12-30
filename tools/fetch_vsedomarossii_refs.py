#!/usr/bin/env python3
"""Индексирует адресные карточки «ВсеДомаРоссии» для улиц квартала."""

import html
import json
import pathlib
import re
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
STREETS = {
    "бульвар Кулибина": 1849,
    "улица Дзержинского": 1795,
    "Московский проспект": 1881,
    "Революционная улица": 1919,
    "улица Свердлова": 1931,
}
BASE = "https://samara.vsedomarossii.ru"


def fetch(url):
    request = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(request, timeout=30) as response:
        return response.read().decode("utf-8", errors="replace")


def main():
    buildings = json.loads((ROOT / "assets/city/block.json").read_text(encoding="utf-8"))["buildings"]
    result = {"source": BASE, "license": "https://vsedomarossii.ru/terms",
              "note": "Сопоставление по улице и номеру; визуальная проверка не выполнена автоматически.",
              "streets": {}, "matches": {}, "unmatched": []}
    for street, street_id in STREETS.items():
        address_ids = {}
        for building in buildings:
            if building.get("street") == street and building.get("number"):
                number = building["number"].strip().upper()
                address_ids.setdefault(number, set()).add(str(building["id"]))
        cards = {}
        page = 1
        while True:
            url = f"{BASE}/en/street/{street_id}?p={page}"
            text = fetch(url)
            for match in re.finditer(r'<a href="([^"]*/en/house/\d+)" class="card house"(.*?)</a>',
                                     text, re.S):
                block = match.group(2)
                name = re.search(r'<meta itemprop="name" content="([^"]+)', block)
                image = re.search(r'<img src="([^"]+)', block)
                if not name:
                    continue
                title = html.unescape(name.group(1))
                number = title.rsplit(",", 1)[-1].strip().upper()
                if number not in address_ids:
                    continue
                cards[number] = {"page_url": match.group(1), "title": title,
                                 "preview_url": html.unescape(image.group(1)) if image else None,
                                 "street_page": url}
            print(f"{street_id} page {page}: {len(cards)}/{len(address_ids)}", flush=True)
            if not re.search(r'<a [^>]*rel="next"', text):
                break
            page += 1
            time.sleep(0.5)
        result["streets"][street] = {"street_url": f"{BASE}/en/street/{street_id}",
                                     "pages": page, "addresses": len(address_ids),
                                     "matched_addresses": len(cards)}
        for number, ids in address_ids.items():
            if number in cards:
                for osm_id in ids:
                    result["matches"][osm_id] = {"street": street, "number": number, **cards[number]}
            else:
                result["unmatched"].append({"street": street, "number": number, "osm_ids": sorted(ids)})
    target = ROOT / "tools/ref_cache/vsedomarossii_index.json"
    target.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
