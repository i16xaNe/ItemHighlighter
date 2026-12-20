"""Verify the shipped catalog against a read-only Fixer installation."""
import argparse
import json
import re
from collections import Counter
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_catalog import hybrid, groups, modifier_key, read


def bilingual(pair):
    en, ru = pair
    assert en and re.search("[A-Za-z]", en) and not re.search("[А-Яа-яЁё]", en), pair
    assert ru and re.search("[А-Яа-яЁё]", ru) and not re.search("[A-Za-z]{3}", ru), pair


def check_exile(folder, catalog):
    bases = read(folder / "base_items.min.json")
    mods = read(folder / "mods.min.json")
    gems = read(folder / "skill_gems.min.json")
    skills = {path.rsplit("/", 1)[-1].lower() for path in gems}
    assert catalog["grantedSkills"].keys() <= skills
    direct = 0
    for cat, data in catalog["categories"].items():
        pools = []
        for pool in data["pools"]:
            ids = {mid for key in pool["mods"] for mid in data["mods"][key]["tiers"]}
            sets = {}
            for path in pool["bases"]:
                base = bases[path]
                # Cradle of Blood uses a unique-only base with generic mana flask tags.
                if path != "Metadata/Items/Flasks/FourFlaskManaUnique1":
                    tags = frozenset(base["tags"])
                    sets[base["domain"], tags] = path
                for mid in base["implicits"]:
                    if mods[mid].get("text"):
                        assert mid in ids, (path, mid)
                for gem in base.get("skills_granted", []) or []:
                    direct += 1
                    assert gem.rsplit("/", 1)[-1].lower() in catalog["skillsByBase"][path], gem
            pools.append((ids, sets))
        for mid, mod in mods.items():
            if not mod.get("text") or mod["is_essence_only"]:
                continue
            if mod["generation_type"] not in ("prefix", "suffix", "corrupted"):
                continue
            abyss = mod["domain"] == "desecrated"
            if abyss and mid.startswith("Map"):
                if cat == "Waystones" and mid.startswith("MapAbyss"):
                    assert any(mid in ids for ids, _ in pools), mid
                continue
            for ids, sets in pools:
                if mid in ids:
                    continue
                for (domain, tags), path in sets.items():
                    if not abyss and domain != mod["domain"]:
                        continue
                    if abyss and cat in ("Rings", "Belts", "Amulets"):
                        tags = tags | {"breach_desecration"}
                    weight = next((w["weight"] for w in mod["spawn_weights"] if w["tag"] in tags), 0)
                    assert weight <= 0, (cat, path, mid)
    for item in catalog["uniqueItems"].values():
        for mod in item["mods"].values():
            assert set(mod["ids"]) <= mods.keys(), mod["ids"]
    print(direct, "direct skill grants and eligible ExileData mod IDs checked")


def check(resources, catalog):
    expected = hybrid(resources, json.loads(json.dumps(catalog)))
    if catalog != expected:
        raise ValueError("Catalog differs from the installed Fixer resources")
    folder = resources / "mod_categories"
    index = read(folder / "base_index.min.json")
    found = {}
    verified = 0
    for cat, data in catalog["categories"].items():
        paths = data["bases"].keys()
        assert not found.keys() & paths, cat
        found.update(dict.fromkeys(paths, cat))
        assert all(len(names) == 2 and all(names) for names in data["bases"].values()), cat
        assert Counter(p for pool in data["pools"] for p in pool["bases"]) == Counter(paths), cat
        assert {m for pool in data["pools"] for m in pool["mods"]} == data["mods"].keys(), cat
        if cat not in index.values():
            continue
        table = read(folder / (cat.replace(" ", "_") + ".json"))
        assert cat == table["category"]
        for group in groups(table):
            block = data["mods"][modifier_key(group)]
            assert block["affix"] == group["affix"] and block["stats"] == group["statKeys"]
            assert all(block["text"]) and all(block.get("divisors", [1, 1]))
            for tier in group["tiers"]:
                row = block["tiers"][tier["id"]]
                assert (row[0], row[1], row[3]) == (tier["tier"], tier["hash32"], tier.get("values", []))
                verified += 1
    assert all(found.get(p) == cat or p.endswith("/TwoHandSwordDev") for p, cat in index.items())
    for slug, item in catalog["uniqueItems"].items():
        assert item["bases"] and set(item["bases"]) <= found.keys(), slug
        assert all(m["ids"] and all(m["text"]) for m in item["mods"].values()), slug
        bilingual(item["name"])
        bilingual(item["details"])
        if any(item["description"]):
            bilingual(item["description"])
    assert sorted(item["sprite"] for item in catalog["uniqueItems"].values()) == list(range(1320, 1834))
    assert catalog["typeSprites"].keys() == catalog["categories"].keys() | {"Any", "Shields"}
    shapes = read(Path(__file__).with_name("type-icons.json"))
    assert catalog["typeSprites"] == {key: i for i, key in enumerate(shapes, 1834)}
    assert len(shapes) <= 25 * 23 - 514
    skills = catalog["grantedSkills"]
    assert catalog["skillSprites"].keys() == skills.keys()
    assert catalog["baseSprites"].keys() == found.keys()
    for name in ("skillSprites", "baseSprites", "mechanics"):
        assert all(0 <= slot < 1320 for slot in catalog[name].values())
    for pair in skills.values():
        bilingual(pair)
    for base, ids in catalog["skillsByBase"].items():
        assert base in found and set(ids) <= skills.keys()
    for data in catalog["categories"].values():
        for pair in data["bases"].values():
            bilingual(pair)
    for data in [*catalog["categories"].values(), *catalog["uniqueItems"].values()]:
        assert set(data.get("skills", [])) <= skills.keys()
        for mod in data["mods"].values():
            bilingual(mod["text"])
            for pair in mod.get("variants", {}).values():
                bilingual(pair)
            if "mechanic" in mod:
                assert mod["mechanic"] in catalog["mechanics"]
            if mod.get("desecrated"):
                assert mod["mechanic"] == "abyss"
    print(len(skills), "skill IDs, bilingual labels and atlas references checked")
    print(len(catalog["uniqueItems"]), "unique items checked")
    print(f'{len(found)} bases, {len(catalog["categories"])} categories, {verified} tier rows verified')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--exile", type=Path, help="Local ExileData export directory")
    args = parser.parse_args()
    catalog = read(args.catalog)
    check(args.resources, catalog)
    if args.exile:
        check_exile(args.exile, catalog)
