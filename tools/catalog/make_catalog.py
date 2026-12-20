"""Reconcile a reviewed offline extension snapshot with the installed Fixer tables."""
import argparse
from collections import defaultdict
import hashlib
import json
import re
from pathlib import Path


SECTIONS = ("prefixes", "suffixes", "essenceOnlyPrefixes", "essenceOnlySuffixes", "runePrefixes", "runeSuffixes")
EXTRA_TYPES = {
    "Flasks/FourFlaskLife": ("Life Flasks", "Флаконы жизни"),
    "Flasks/FourFlaskMana": ("Mana Flasks", "Флаконы маны"),
    "Flasks/FourCharm": ("Charms", "Обереги"),
    "Relics/SanctumRelic": ("Relics", "Реликвии"),
    "Relics/SanctumSpecialRelic": ("Sanctified Relics", "Освящённые реликвии"),
    "Weapons/TwoHandWeapon/FishingRods/": ("Fishing Rods", "Удочки"),
}


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def names(resources, locale, table="baseitemtypes"):
    prefix = f"balance/{table}/"
    result = {}
    for row in read(resources / "text" / locale / "catalog.json")["entries"]:
        for source in row[-1] if isinstance(row[-1], list) else ():
            if source.startswith(prefix) and source.endswith("/Name"):
                result[source[len(prefix):-5]] = row[1]
    return result


def plain_text(text):
    return re.sub(r"\[(?:[^\]|]+\|)?([^\]]+)\]", r"\1", text)


def stat_translations(resources, stats, filename="stat_descriptions.csd"):
    source = resources / "autocraft/descriptions" / filename
    templates = {}
    if not source.exists():
        return templates
    placeholder = re.compile(r"\{(\d+)(?::[^}]+)?\}")
    for block in source.read_text(encoding="utf-16").split("description\n")[1:]:
        header, _, body = block.strip().partition("\n")
        stat_ids = stats.intersection(header.split()[1:])
        if not stat_ids:
            continue
        english = body.split('lang "', 1)[0]
        russian = body.partition('lang "Russian"')[2].split('lang "', 1)[0]
        en_rows, ru_rows = (dict(re.findall(r'^\s*([^"\n]+?)\s+"([^"\n]+)"', txt, re.M))
                            for txt in (english, russian))
        for condition, english_text in en_rows.items():
            if condition not in ru_rows:
                continue
            english_text = plain_text(english_text).replace("{}", "{0}").replace(r"\n", "\n")
            pieces = placeholder.split(english_text)
            number = r"-?\d+(?:\.\d+)?"
            pattern = "".join(re.escape(piece) if i % 2 == 0 else rf"([+-]?(?:#|\({number}-{number}\)|\d+(?:\.\d+)?))"
                              for i, piece in enumerate(pieces))
            ru_text = plain_text(ru_rows[condition]).replace("{}", "{0}").replace(r"\n", "\n")
            template = (re.compile(pattern), pieces[1::2], ru_text)
            for stat_id in stat_ids:
                templates.setdefault(stat_id, []).append(template)
    return templates


def translated_stat(mod, templates, english):
    def translate(line):
        for stat in mod["statKeys"]:
            for pattern, indices, text in templates.get(stat, ()):
                if match := pattern.fullmatch(line):
                    values = dict(zip(indices, match.groups()))
                    placeholders = re.findall(r"\{(\d+)(?::[^}]+)?\}", text)
                    if all(index in values for index in placeholders):
                        return re.sub(r"\{(\d+)(?::[^}]+)?\}", lambda m: values[m[1]], text)
        return None

    translated = translate(english)
    if translated is None:
        translated = "\n".join(translate(line) or line for line in english.splitlines())
    return translated


DISPLAY_DIVISORS = {
    "base_life_regeneration_rate_per_minute": 60, "generate_x_charges_for_any_flask_per_minute": 60,
    "allies_in_presence_life_regeneration_rate_per_minute": 60,
    "melee_range_+": 10,
    "local_flask_gain_X_charges_every_minute": 60, "map_player_dodge_roll_base_travel_distance": 10,
    "generate_x_charges_for_charms_per_minute": 60, "generate_x_charges_for_life_flasks_per_minute": 60,
    "generate_x_charges_for_mana_flasks_per_minute": 60, "life_regeneration_rate_per_minute_%": 60,
    "base_thorns_critical_strike_chance": 100, "fire_spell_additional_critical_strike_chance_permyriad": 100,
    "base_life_leech_from_physical_attack_damage_permyriad": 100,
    "base_mana_leech_from_physical_attack_damage_permyriad": 100,
    "local_life_leech_from_physical_damage_permyriad": 100,
    "local_mana_leech_from_physical_damage_permyriad": 100,
    "local_critical_strike_chance": 100,
    "map_ritual_offered_rewards_from_rerolls_have_permyriad_chance_to_cost_no_tribute": 100,
    "map_player_death_mark_on_rare_unique_kill_ms": 1000, "rage_loss_delay_ms_+": 1000,
    "dodge_roll_base_travel_distance": 10,
}

ONE_DECIMAL_ROLLS = {
    "base_life_regeneration_rate_per_minute", "allies_in_presence_life_regeneration_rate_per_minute",
    "dodge_roll_base_travel_distance", "map_player_dodge_roll_base_travel_distance", "melee_range_+",
}


def negative_display_stats(resources):
    result = set()
    for path in (resources / "autocraft/descriptions").glob("*stat_descriptions.csd"):
        for block in path.read_text(encoding="utf-16").split("description\n")[1:]:
            header, _, body = block.strip().partition("\n")
            stats = header.split()[1:]
            for line in body.split('lang "', 1)[0].splitlines():
                for position in re.findall(r"\bnegate\s+(\d+)", line.rpartition('"')[2]):
                    index = int(position) - 1
                    if 0 <= index < len(stats):
                        result.add(stats[index])
    return result


def add_display_units(categories, negate):
    for category in categories.values():
        for block in category["mods"].values():
            offset = block.get("valueOffset", 0)
            divisors = list(block.get("divisors", (1, 1)))
            precision = [2, 2]
            for component, stat in enumerate(block["stats"][offset:2]):
                index = offset + component
                ranges = [row[3][index] for row in block["tiers"].values()
                          if len(row) > 3 and index < len(row[3]) and len(row[3][index]) == 2]
                if stat in negate and ranges and all(pair[1] is not None and pair[1] < 0 for pair in ranges):
                    divisors[component] = -abs(divisors[component])
                divisors[component] = (-1 if divisors[component] < 0 else 1) * DISPLAY_DIVISORS.get(
                    stat, abs(divisors[component]))
                if stat in ONE_DECIMAL_ROLLS:
                    precision[component] = 1
            if divisors != [1, 1]:
                block["divisors"] = divisors
            if precision != [2, 2]:
                block["precision"] = precision


def modifier_key(group):
    # Keep the existing IDs for rules written by previous plugin versions.
    fields = ("affix", "family", "statKeys", "raw", "rune", "radiusJewelType", "sign")
    signature = json.dumps([group.get(k) for k in fields], ensure_ascii=False)
    return hashlib.sha256(signature.encode()).hexdigest()[:20]


def groups(table):
    for section in SECTIONS:
        for group in table.get(section, []):
            if group["tiers"]:
                yield group


def modifiers(table, local, templates):
    result = {}
    for group in groups(table):
        rows = group["tiers"]
        english = group["text"]
        russian = next((local["mods"][str(row["hash32"])]["text"] for row in rows
                        if str(row["hash32"]) in local.get("mods", {})), None)
        if not russian:
            russian = translated_stat(group, templates, english.replace(" / ", "\n")).replace("\n", " / ")
        if rune := group.get("rune"):
            english += " · " + rune
            russian += " · " + local.get("runes", {}).get(rune, rune)
        stats = group["statKeys"]
        block = result.setdefault(modifier_key(group), {
            "text": [english, russian], "tiers": {}, "affix": group["affix"], "stats": stats,
        })
        if len(stats) == 2 and stats[1].endswith("_additional_core_league_level"):
            block["values"] = 1
        for row in rows:
            translated = local.get("affixes", {}).get(str(row["hash32"]), [])
            names = list(dict.fromkeys([row.get("name", ""), *translated]))
            block["tiers"][row["id"]] = [row["tier"], row["hash32"], names, row.get("values", [])]
    for locale in (0, 1):
        labels = defaultdict(list)
        for block in result.values():
            labels[block["affix"], block["text"][locale]].append(block)
        for duplicates in labels.values():
            if len(duplicates) > 1:
                for block in duplicates:
                    block["text"][locale] += " · " + next(iter(block["tiers"]))
    return result


def base_pools(category, bases, mods):
    # Fixer groups most rolls by class. Only narrow a tablet pool when its
    # mechanic is explicitly present in both the base ID and the modifier ID.
    if category != "Tablet":
        return [{"bases": bases, "mods": sorted(mods)}]
    mechanics = {Path(p).name.removesuffix("Augment") for p in bases}
    pools = []
    for path in bases:
        available = []
        for key, block in mods.items():
            owners = {m for m in mechanics if any(i.startswith("Tower" + m) for i in block["tiers"])}
            if not owners or Path(path).name.removesuffix("Augment") in owners:
                available.append(key)
        pools.append({"bases": [path], "mods": sorted(available)})
    return pools


def generate(resources):
    folder = resources / "mod_categories"
    index = read(folder / "base_index.min.json")
    tables = {cat: read(folder / (cat.replace(" ", "_") + ".json")) for cat in sorted(set(index.values()))}
    locale_file = resources / "autocraft/i18n/ru.json"
    local = read(locale_file) if locale_file.exists() else {}
    labels = {code: names(resources, code) if (resources / "text" / code / "catalog.json").exists() else {}
              for code in ("en", "ru")}
    texts = set(labels["en"]) | set(labels["ru"])
    extras = {}
    for path in sorted(texts):
        for prefix, (category, russian) in EXTRA_TYPES.items():
            if path.startswith("Metadata/Items/" + prefix) and path not in index:
                index[path] = category
                extras[category] = russian
                break

    def label(path):
        fallback = path.rsplit("/", 1)[-1]
        en = labels["en"].get(path) or labels["ru"].get(path) or fallback
        ru = labels["ru"].get(path) or en
        return [s.removeprefix("[DNT] ") for s in (en, ru)]

    stats = {stat for table in tables.values() for group in groups(table) for stat in group["statKeys"]}
    templates = stat_translations(resources, stats)
    categories = {}
    for cat in sorted(set(index.values())):
        table = tables.get(cat, {})
        descriptions = templates
        if cat in ("Waystones", "Tablet"):
            filename = "map_stat_descriptions.csd" if cat == "Waystones" else "tablet_stat_descriptions.csd"
            descriptions = stat_translations(resources, stats, filename)
        bases = sorted(path for path, c in index.items() if c == cat)
        mods = modifiers(table, local, descriptions)
        entry = categories[cat] = {
            "ru": local.get("categories", {}).get(cat, extras.get(cat, cat)),
            "bases": {path: label(path) for path in bases},
            "mods": mods,
            "pools": base_pools(cat, bases, mods)
        }
        if cat in ("Body Armours", "Boots", "Gloves", "Helmets"):
            entry["defences"] = {
                path: sum(mask for token, mask in (("Str", 1), ("Dex", 2), ("Int", 4)) if token in Path(path).name)
                for path in bases
            }
    add_display_units(categories, negative_display_stats(resources))
    skills = {}
    for path in sorted(texts):
        if re.match(r"^Metadata/Items/Gems?/SkillGem", path, re.I):
            key = path.rsplit("/", 1)[-1].lower()
            if not key.startswith(("skillgemunknown", "skillgemplayerdefault")):
                skills[key] = label(path)
    return {"format": 3, "source": "Fixer", "categories": categories, "grantedSkills": skills}


def hybrid(resources, snapshot, steam_build=None):
    if snapshot["format"] != 6:
        raise ValueError("A reviewed format 6 snapshot with atlas references is required")
    live = generate(resources)
    cats = snapshot["categories"]
    for key, data in cats.items():
        current = live["categories"].get(key, {})
        for path in current.get("bases", {}):
            if path not in data["bases"] and not path.endswith("/TwoHandSwordDev"):
                raise ValueError(f"Review new base pool for {path}")
        for mid, group in current.get("mods", {}).items():
            cached = data["mods"].get(mid)
            if not cached or any(cached[field] != group[field] for field in ("stats", "affix", "tiers")):
                raise ValueError(f"Review changed group {key}/{mid} before updating the snapshot")
            cached["tiers"] = group["tiers"]
    if live["categories"].keys() - cats.keys():
        raise ValueError("New Fixer categories require reviewed pools")
    for key in live["grantedSkills"]:
        if key.startswith(("skillgemuncut", "skillgemplaytest")) or key in {
                "skillgemunusable", "skillgemdominatingaura"}:
            continue
        if key not in snapshot["grantedSkills"]:
            raise ValueError(f"Review granted skill and artwork for {key}")
    manifest = read(resources / "gamedata/installed.json")
    tracked = {"modcat", "mapmods", "identity", "datschema"}
    stamps = {g["id"]: g["archive_sha256"] for g in manifest["groups"] if g["id"] in tracked}
    if stamps.keys() != tracked:
        raise ValueError("Incomplete Fixer resource manifest")
    if snapshot.get("resources", stamps) != stamps and not steam_build:
        raise ValueError("Review resource changes and specify --steam-build for the new target")
    if steam_build is not None:
        if not steam_build.isdecimal() or int(steam_build) <= 0:
            raise ValueError("Invalid Steam target")
        snapshot["steamBuild"] = steam_build
    snapshot.update(format=6, sources=["Fixer", "ExileData", "PoE2DB"], resources=stamps)
    return snapshot


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--snapshot", type=Path, help="Defaults to the existing extended output")
    parser.add_argument("--steam-build", help="Target build ID from the reviewed Steam manifest")
    args = parser.parse_args()
    catalog = hybrid(args.resources, read(args.snapshot or args.output), args.steam_build)
    payload = json.dumps(catalog, ensure_ascii=False, separators=(",", ":"))
    temporary = args.output.with_suffix(".json.tmp")
    temporary.write_text(payload, encoding="utf-8")
    temporary.replace(args.output)
    cats = catalog["categories"]
    print(len(cats), "categories,", sum(len(c["bases"]) for c in cats.values()), "bases,",
          sum(len(c["mods"]) for c in cats.values()), "modifier groups")
