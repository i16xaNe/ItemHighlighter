"""Check exported IDs, pools and tier values against the same inputs used by make_catalog.py."""
import argparse
from collections import Counter, defaultdict
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_catalog import can_spawn, read


def check(resources, catalog, items, mods):
    folder = resources / "mod_categories"
    index = read(folder / "base_index.min.json")
    expected = {p: c for p, c in index.items() if items[p]["release_state"] != "unreleased"}
    found = {}
    verified = 0
    natural = defaultdict(dict)
    for key, mod in mods.items():
        if (mod.get("text") and not mod["is_essence_only"] and
                mod["generation_type"] in ("prefix", "suffix")):
            natural[mod["domain"]][key] = mod

    @lru_cache(maxsize=None)
    def affixes(domain, tags):
        return {key for key, mod in natural[domain].items() if can_spawn(mod, tags)}

    for cat, data in catalog["categories"].items():
        paths = data["bases"].keys()
        assert not found.keys() & paths, cat
        found.update(dict.fromkeys(paths, cat))
        assert Counter(p for pool in data["pools"] for p in pool["bases"]) == Counter(paths), cat
        for pool in data["pools"]:
            assert set(pool["mods"]) <= data["mods"].keys(), cat
            pool_ids = {i for m in pool["mods"] for i in data["mods"][m]["tiers"]}
            for path in pool["bases"]:
                base = items[path]
                native = {i for i in base["implicits"] if mods[i].get("text")}
                assert native <= pool_ids, (path, native - pool_ids)
                if "FlaskManaUnique" not in path:
                    allowed = affixes(base["domain"], frozenset(base["tags"]))
                    assert allowed <= pool_ids, (path, allowed - pool_ids)
        available = {m for pool in data["pools"] for m in pool["mods"]}
        assert available == data["mods"].keys(), (cat, data["mods"].keys() - available)
        ids = {i for m in data["mods"].values() for i in m["tiers"]}
        assert ids <= mods.keys(), (cat, ids - mods.keys())
        for alias, target in data.get("modifierAliases", {}).items():
            assert alias not in data["mods"] and target in data["mods"], (cat, alias)
        if cat not in index.values():
            continue
        table = read(folder / (cat.replace(" ", "_") + ".json"))
        for section in ("prefixes", "suffixes", "essenceOnlyPrefixes", "essenceOnlySuffixes",
                        "runePrefixes", "runeSuffixes"):
            for group in table.get(section, []):
                fields = ("affix", "family", "statKeys", "raw", "rune", "radiusJewelType", "sign")
                signature = json.dumps([group.get(k) for k in fields], ensure_ascii=False).encode()
                key = hashlib.sha256(signature).hexdigest()[:20]
                for tier in group["tiers"]:
                    row = data["mods"][key]["tiers"][tier["id"]]
                    assert (row[0], row[1], row[3]) == (tier["tier"], tier["hash32"], tier.get("values", [])), (
                        cat, key, tier["id"])
                    verified += 1
    assert expected.items() <= found.items(), expected.items() - found.items()
    assert found.keys() == catalog["baseDetails"].keys(), "missing or obsolete base details"
    for slug, unique in catalog["uniqueItems"].items():
        assert unique["bases"] and set(unique["bases"]) <= found.keys(), slug
        assert len(unique["name"]) == 2 and all(unique["name"]), slug
        for key, mod in unique["mods"].items():
            assert mod["ids"] and set(mod["ids"]) <= mods.keys(), (slug, key)
            assert all(mod["divisors"]), (slug, key)
    print(f'{len(expected)} Fixer bases, {len(found)} total, {len(catalog["categories"])} categories')
    print(f'{verified} Fixer tier rows, {sum(len(c["mods"]) for c in catalog["categories"].values())} mod groups')
    print(f'{len(catalog["uniqueItems"])} uniques, {sum(len(i["mods"]) for i in catalog["uniqueItems"].values())} unique mod groups')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--base-items", required=True, type=Path)
    parser.add_argument("--mods", required=True, type=Path)
    args = parser.parse_args()
    check(args.resources, read(args.catalog), read(args.base_items), read(args.mods))
