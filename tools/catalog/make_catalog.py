"""Build the bilingual catalog from read-only Fixer resources and RePoE-format exports.

Fixer's tables supply the modifier lists and tier numbers for each item class.
The previous catalog can supply Russian labels when AutoCraft translations are absent.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path

RU_FALLBACK = {
    "+20% to Maximum Quality": "+20% к максимальному качеству",
    "+25% to Maximum Quality": "+25% к максимальному качеству",
    "#% increased Expedition Explosive Area of Effect in Map": "#% увеличение области действия взрывчатки Экспедиции на карте",
    "Expeditions contain 1 Vaal Relic in Map": "Экспедиции на карте содержат 1 реликвию ваал",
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


DEFENCE_CATEGORIES = {"Body Armours", "Gloves", "Boots", "Helmets"}
SHIELD_SUBTYPES = {"Crest Shields", "Targes", "Tower Shields"}

ABYSS_RU = {
    "MapAbyssalOverrun": "В области # дополнительных Бездн. Область захвачена Бездной. Из Бездн появляются 3 дополнительных редких монстра",
    "MapAbyssalAdditionalPits": "В области можно встретить дополнительных Бездн: #",
    "MapAbyssalIncreasedAbyssMonsters": "Из Бездн появляется на #% больше монстров",
    "MapAbyssalAbyssMonsterExperience": "Монстры Бездны дают на #% больше опыта",
    "MapAbyssCracksAlwaysLeadToDepths": "Бездны ведут в глубины Бездны",
    "MapAbyssAlwaysContainsBoss": "Бездны ведут к боссу Бездны",
    "MapAbyssCracksAllMagicMonsterChance": "Трещины Бездны с шансом #%, а провалы с шансом #% порождают только волшебных или более редких монстров",
    "MapAbyssDifficultyRewardIncreasePerPit": "С каждым закрытым провалом увеличиваются сила монстров Бездны и награда за них",
    "MapAbyssContainsHarvester": "В области есть дополнительная королева инкубатора",
    "MapAbyssRareMonstersAbyssalModifier": "У изначальных редких монстров в области есть 1 дополнительное свойство Бездны",
    "MapAbyssGuaranteeRewards": "Провалы Бездны в области всегда содержат награды",
    "MapAbyssModManaSiphonGround": "Область содержит участки вытягивающей ману земли",
    "MapAbyssRareMonstersSoulEater": "Изначальные редкие монстры поглощают души убитых рядом монстров. Игроки крадут поглощённые души при убийстве этих редких монстров",
    "MapAbyssVines": "При нанесении удара монстры накладывают 1 цепкую лиану",
    "MapAbyssActionSpeed": "У игроков на 3% меньше скорости передвижения и применения умений за каждое недавно использованное умение",
    "MapAbyssDamageRotation": "Игроки и их приспешники не наносят урон в течение 3 из каждых 10 секунд",
    "MapAbyssMarkedForDeath": "После убийства редкого или уникального монстра игроки обрекаются на смерть на 10 секунд",
}


def add_abyss_mods(entry, mod_tags, mods):
    for key, mod in mods.items():
        if mod["domain"] != "desecrated" or not key.startswith("MapAbyss") or not mod.get("text"):
            continue
        text = re.sub(r"\[(?:[^\]|]+\|)?([^\]]+)\]", r"\1", mod["text"])
        text = re.sub(r"\(\d+-\d+\)", "#", text).replace("\n", " · ")
        stats = mod["stats"][:max(1, min(2, text.count("#")))]
        mod_tags[key] = set()
        entry["mods"][key] = {
            "text": [text, ABYSS_RU.get(key, text)], "icon": "MapAbyss", "affix": mod["generation_type"],
            "stats": [s["id"] for s in stats],
            "tiers": {key: [1, None, [mod["name"]], [[s["min"], s["max"]] for s in stats]]},
        }


def defence_mask(item):
    properties = item.get("properties", {})
    mask = sum(bit for key, bit in (("armour", 1), ("evasion", 2), ("energy_shield", 4))
               if (properties.get(key) or {}).get("max", 0) > 0)
    if mask:
        return mask
    for tag in item.get("tags", []):
        parts = tag.removesuffix("_armour").split("_")
        if tag.endswith("_armour") and all(p in ("str", "dex", "int") for p in parts):
            return sum(bit for attr, bit in (("str", 1), ("dex", 2), ("int", 4)) if attr in parts)
    return 0


def can_spawn(mod, tags):
    return next((row["weight"] for row in mod["spawn_weights"] if row["tag"] in tags), 0) > 0


def plain_text(text):
    return re.sub(r"\[(?:[^\]|]+\|)?([^\]]+)\]", r"\1", text)


def stat_translations(resources, mods, filename="stat_descriptions.csd"):
    stats = {stat["id"] for mod in mods.values() for stat in mod["stats"]}
    source = resources / "autocraft/descriptions" / filename
    templates = {}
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
        for stat in mod["stats"]:
            for pattern, indices, text in templates.get(stat["id"], ()):
                if match := pattern.fullmatch(line):
                    values = dict(zip(indices, match.groups()))
                    placeholders = re.findall(r"\{(\d+)(?::[^}]+)?\}", text)
                    if all(index in values for index in placeholders):
                        return re.sub(r"\{(\d+)(?::[^}]+)?\}", lambda m: values[m[1]], text)
        return None

    translated = translate(english)
    if translated is None:
        translated = "\n".join(translate(line) or RU_FALLBACK.get(line, line) for line in english.splitlines())
    return translated


def desecrated_label(mod, templates):
    english = plain_text(re.sub(r"\(-?\d+(?:\.\d+)?--?\d+(?:\.\d+)?\)", "#", mod["text"]))
    russian = translated_stat(mod, templates, english)
    return [" · ".join(english.splitlines()) + " · Desecrated",
            " · ".join(russian.splitlines()) + " · Очернённое"]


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


def add_desecrated_gear(entry, items, mod_tags, gear_mods, templates, affix_names, category):
    base_tags = {frozenset(items[path]["tags"]) for path in entry["bases"]}
    for key, mod in gear_mods.items():
        extra = set()
        if any(w["tag"] == "breach_desecration" for w in mod["spawn_weights"]):
            if category not in ("Amulets", "Belts", "Rings"):
                continue
            extra.add("breach_desecration")
        if not any(can_spawn(mod, tags | extra) for tags in base_tags):
            continue
        stats = mod["stats"][:2]
        ru_affix = affix_names.get(key, "")
        names_for_tier = [mod["name"], *(re.findall(r"\{([^{}]+)\}", ru_affix) or [ru_affix])]
        block = entry["mods"][key] = {
            "text": desecrated_label(mod, templates), "icon": "MapAbyss", "affix": mod["generation_type"], "desecrated": True,
            "stats": [s["id"] for s in stats],
            "tiers": {key: [1, None, list(dict.fromkeys(names_for_tier)), [[s["min"], s["max"]] for s in stats]]},
        }
        units = [DISPLAY_DIVISORS.get(s["id"], 1) * (-1 if s["max"] < 0 else 1) for s in stats]
        if any(value != 1 for value in units):
            block["divisors"] = (units + [1, 1])[:2]
        mod_tags[key] = extra


def add_mod_pools(entry, items, mod_tags, mods):
    bases_by_tags = {}
    for path in entry["bases"]:
        bases_by_tags.setdefault(frozenset(items[path]["tags"]), []).append(path)
    pools = {}
    for tags, paths in bases_by_tags.items():
        allowed = []
        for key, block in entry["mods"].items():
            active_tags = tags | mod_tags[key]
            if any(can_spawn(mods[id], active_tags) for id in block["tiers"]):
                allowed.append(key)
        pools.setdefault(tuple(allowed), []).extend(paths)
    entry["pools"] = [{"bases": paths, "mods": keys} for keys, paths in pools.items()]


TABLET_ICONS = {
    "TowerExperienceGainIncrease": "experience", "TowerDroppedGoldIncrease": "gold",
    "TowerPackSizeIncrease": "packsize", "TowerDroppedItemRarityIncrease": "itemrarity",
    "TowerRareChestCount": "rarechest", "TowerMagicPackIncrease": "magicmonsters",
    "TowerMonsterRarityIncrease": "monsterrarity", "TowerRarePackIncrease": "raremonsters",
    "TowerMonsterEffectiveness": "effectiveness", "TowerMapDroppedMapsIncrease": "waystones",
    "TowerMapAdditionalModifier": "randommodifier", "TowerMapAdditionalUniqueMonsterModifier": "uniquemodifier",
    "TowerAbyssDepths": "abyssaldepths",
    "TowerExpeditionChanceForVerisiumRemnant": "expeditionremnant",
    "TowerExpedition2RunicModPassover": "expeditionremnant",
    "TowerExpeditionIncreasedVerisium": "expeditionremnant",
    "TowerAbyss": "abyss", "TowerBreach": "breach", "TowerDelirium": "delirium",
    "TowerExpedition": "expedition", "TowerIncursion": "incursion", "TowerRitual": "ritual",
    "TowerMapBoss": "mapboss", "TowerAdditionalAzmeriWisp": "azmerispirit",
    "TowerAdditionalSpirit": "azmerispirit", "TowerStoneCircle": "stonecircle",
    "TowerAdditionalStoneCircle": "stonecircle", "TowerAdditionalExile": "rogueexile",
    "TowerAdditionalEssence": "essence", "TowerAdditionalShrine": "shrine",
    "TowerAdditionalStrongbox": "strongbox",
}


def tablet_icon(mod_id):
    return next((icon for prefix, icon in TABLET_ICONS.items() if mod_id.startswith(prefix)), None)


def base_stats(item, mods):
    p = item["properties"]
    lines = [[], []]

    def add(en, ru, value):
        lines[0].append(f"{en}: {value}")
        lines[1].append(f"{ru}: {value}")

    def span(low, high):
        return str(low) if low == high else f"{low}–{high}"

    if p.get("attack_time"):
        local = {s["id"]: s["min"] for key in item["implicits"] for s in mods[key]["stats"]}
        elements = (("fire", "Fire", "огонь"), ("cold", "Cold", "холод"),
                    ("lightning", "Lightning", "молния"), ("chaos", "Chaos", "хаос"))
        base = span(p["physical_damage_min"], p["physical_damage_max"])
        converted = [(en, ru, percent) for tag, en, ru in elements
                     if (percent := local.get(f"local_weapon_implicit_hidden_%_base_damage_is_{tag}"))]
        if converted:
            add("Base damage", "Базовый урон", base)
            for en, ru, percent in converted:
                add(f"Base damage as {en}", f"Доля базового урона ({ru})", f"{percent}%")
        else:
            add("Physical damage", "Физический урон", base)
        for tag, en, ru in elements:
            low, high = (local.get(f"local_weapon_implicit_hidden_added_{end}_{tag}_damage")
                         for end in ("minimum", "maximum"))
            if low is not None and high is not None:
                add(f"{en} damage", f"Урон ({ru})", span(low, high))
        if p.get("critical_strike_chance") is not None:
            add("Critical hit chance", "Шанс критического удара", f"{p['critical_strike_chance'] / 100:g}%")
        add("Attacks per second", "Атак в секунду", f"{1000 / p['attack_time']:.2f}")
    for key, en, ru in (("armour", "Armour", "Броня"), ("evasion", "Evasion", "Уклонение"),
                        ("energy_shield", "Energy shield", "Энергетический щит"), ("ward", "Runic ward", "Рунический барьер")):
        if (value := p.get(key)) and value["max"]:
            add(en, ru, span(value["min"], value["max"]))
    if p.get("block"):
        add("Block chance", "Шанс блока", f"{p['block']}%")
    req = item.get("requirements") or {}
    for lang in (0, 1):
        parts = []
        if req.get("level"):
            parts.append(("Level " if lang == 0 else "уровень ") + str(req["level"]))
        for key, en, ru in (("strength", "Str", "силы"), ("dexterity", "Dex", "ловкости"), ("intelligence", "Int", "интеллекта")):
            if req.get(key):
                parts.append(f"{req[key]} {ru if lang else en}")
        if parts:
            if lines[lang]:
                lines[lang].append("")
            lines[lang].append(("Требуется: " if lang else "Requires: ") + ", ".join(parts))
    return ["\n".join(rows) for rows in lines]


def inventory_affixes(entry, items, mods, templates, affix_names, icons):
    bases = {(items[b]["domain"], frozenset(items[b]["tags"])) for b in entry["bases"]}
    families = {}
    for key, mod in mods.items():
        if mod["generation_type"] in ("prefix", "suffix", "corrupted") and any(
                domain == mod["domain"] and can_spawn(mod, tags) for domain, tags in bases):
            families.setdefault((mod["generation_type"], mod["type"]), []).append((key, mod))

    for (side, family), rows in sorted(families.items()):
        levels = sorted({m["required_level"] for _, m in rows}, reverse=True)
        representative = max((m for _, m in rows), key=lambda m: (m["text"].count("("), m["required_level"]))
        stats = representative["stats"]
        label = plain_text(representative["text"])
        if len(levels) > 1:
            ranges = r"\(\d+(?:\.\d+)?-\d+(?:\.\d+)?\)"
            label = re.sub(ranges if re.search(ranges, label) else r"\d+(?:\.\d+)?", "#", label)
        key = f"inventory/{side}/{family}"
        block = entry["mods"][key] = {
            "text": [s.replace("\n", " · ") for s in (label, translated_stat(representative, templates, label))],
            "icon": icons.get(stats[0]["id"], "TypeRelics" if representative["domain"] == "sanctum_relic" else "GearFlask"),
            "affix": "implicit" if side == "corrupted" else side,
            "stats": [s["id"] for s in stats], "tiers": {},
        }
        if side in ("prefix", "suffix"):
            block["explicitOnly"] = True
        if side == "corrupted":
            block["text"] = [block["text"][0] + " · Corrupted", block["text"][1] + " · Осквернение"]
        units = [DISPLAY_DIVISORS.get(s["id"], 1) * (-1 if s["max"] < 0 else 1) for s in stats]
        if any(unit != 1 for unit in units):
            block["divisors"] = (units + [1, 1])[:2]
        for id_, mod in rows:
            affix = affix_names.get(id_, "")
            names_for_tier = [mod["name"], *(re.findall(r"\{([^{}]+)\}", affix) or [affix])]
            block["tiers"][id_] = [levels.index(mod["required_level"]) + 1, None,
                                   list(dict.fromkeys(filter(None, names_for_tier))),
                                   [[s["min"], s["max"]] for s in mod["stats"]]]
    rolled = list(entry["mods"].items())
    pools = {}
    for path in entry["bases"]:
        base = items[path]
        # Unique-only flasks do not roll ordinary flask affixes.
        allowed = [] if "FlaskManaUnique" in path else [
            key for key, block in rolled if any(can_spawn(mods[id_], base["tags"]) for id_ in block["tiers"])]
        for id_ in base["implicits"]:
            mod = mods[id_]
            key = "implicit/" + id_
            text = plain_text(mod["text"])
            entry["mods"][key] = {
                "text": [text, translated_stat(mod, templates, text)], "affix": "implicit",
                "icon": "TypeCharms", "stats": [s["id"] for s in mod["stats"]], "values": 0,
                "tiers": {id_: [1, None, [], [[s["min"], s["max"]] for s in mod["stats"]]]},
            }
            allowed.append(key)
        pools.setdefault(tuple(allowed), []).append(path)
    entry["pools"] = [{"bases": paths, "mods": keys} for keys, paths in pools.items()]


def add_inventory_categories(result, en, ru, items, art, mods, templates, affix_names, icons):
    categories = result["categories"]
    groups = (
        ("Life Flasks", "Флаконы жизни", r"Flasks/FourFlaskLife[0-9]+"),
        ("Mana Flasks", "Флаконы маны", r"Flasks/FourFlaskMana(?:Unique)?[0-9]+"),
        ("Charms", "Обереги", r"Flasks/FourCharm[0-9]+"),
        ("Relics", "Реликвии", r"Relics/SanctumRelic[0-9]+x[0-9]+"),
        ("Sanctified Relics", "Священные реликвии", r"Relics/SanctumSpecialRelic[0-9]+"),
        ("Fishing Rods", "Удочки", r"Weapons/TwoHandWeapon/FishingRods/FishingRod[0-9]+"),
    )
    known = {base for category in categories.values() for base in category["bases"]}
    for category, label, pattern in groups:
        bases = {base: [name, ru.get(base, name)] for base, name in sorted(en.items())
                 if base not in known and base in items and items[base].get("release_state") != "unreleased"
                 and re.fullmatch("Metadata/Items/" + pattern, base)}
        if bases:
            entry = {"ru": label, "bases": bases, "mods": {}, "pools": []}
            for base in bases:
                item = items[base]
                image = item["visual_identity"]["dds_file"].removesuffix(".dds") + ".png"
                level = (item.get("requirements") or {}).get("level") or 0
                result["baseDetails"][base] = [art.get(image, -1), level, ["", ""], base_stats(item, {})]
            inventory_affixes(entry, items, mods, templates, affix_names, icons)
            combined = categories.setdefault(category, {"ru": label, "bases": {}, "mods": {}, "pools": []})
            combined["bases"].update(bases)
            combined["mods"].update(entry["mods"])
            combined["pools"].extend(entry["pools"])


def add_item_implicits(categories, items, mods, resources, icons):
    bases = {path for category in categories.values() for path in category["bases"]}
    corrupt = {key: mod for key, mod in mods.items()
               if mod["generation_type"] == "corrupted" and mod.get("text")}
    native = {key: mods[key] for path in bases for key in items[path]["implicits"] if mods[key].get("text")}
    templates = stat_translations(resources, {**native, **corrupt})
    for category in categories.values():
        known = {id_: key for key, block in category["mods"].items() if block["affix"] == "implicit"
                 for id_ in block["tiers"]}
        regrouped = {}
        for pool in category["pools"]:
            regular = [key for key in pool["mods"] if category["mods"][key]["affix"] != "implicit"]
            for path in pool["bases"]:
                base = items[path]
                rolled = [id_ for id_, mod in corrupt.items()
                          if mod["domain"] == base["domain"] and can_spawn(mod, base["tags"])]
                available = []
                for id_ in [id_ for id_ in base["implicits"] if id_ in native] + rolled:
                    mod = mods[id_]
                    corrupted = id_ in corrupt
                    key = known.setdefault(id_, ("corrupted/" if corrupted else "implicit/") + id_)
                    if key not in category["mods"]:
                        stats = mod["stats"][:2]
                        text = plain_text(mod["text"])
                        offset = int(len(stats) == 2 and ("_hidden_" in stats[0]["id"] or
                                     stats[0]["max"] == stats[0]["min"] == 0))
                        visible = [s for s in stats[offset:] if s["min"] or s["max"]]
                        en, ru = (s.replace("\n", " · ") for s in (text, translated_stat(mod, templates, text)))
                        if stats and re.fullmatch(r"tower_add_\w+_to_X_maps", stats[0]["id"]):
                            en = en.partition("·")[0].rstrip() + " · # uses remaining"
                            ru = ru.partition("·")[0].rstrip() + " · Осталось использований: #"
                        block = category["mods"][key] = {
                            "text": [en, ru], "affix": "implicit", "stats": [s["id"] for s in stats],
                            "values": len(visible) if re.search(r"\d", text) else 0,
                            "tiers": {id_: [0, None, [], [[s["min"], s["max"]] for s in stats]]},
                        }
                        if stats and stats[0]["id"] in icons:
                            block["icon"] = icons[stats[0]["id"]]
                        if offset:
                            block["valueOffset"] = offset
                        divisors = [DISPLAY_DIVISORS.get(s["id"], 1) *
                                    (-1 if s["max"] < 0 and "reduced" in text.lower() else 1) for s in visible]
                        if any(v != 1 for v in divisors):
                            block["divisors"] = (divisors + [1, 1])[:2]
                    if corrupted:
                        category["mods"][key]["icon"] = "VaalOrb"
                        category["mods"][key]["corrupted"] = True
                    available.append(key)
                regrouped.setdefault(tuple(regular + sorted(set(available))), []).append(path)
        category["pools"] = [{"bases": paths, "mods": keys} for keys, paths in regrouped.items()]


def add_granted_skills(result, items, en, ru):
    def skill_id(path):
        return path.rsplit("/", 1)[-1].lower()

    skills = result["grantedSkills"] = {}
    for path, item in sorted(items.items()):
        if not re.match(r"^Metadata/Items/Gems?/SkillGem", path, re.I):
            continue
        id_ = skill_id(path)
        if id_.startswith(("skillgemunknown", "skillgemplayerdefault")):
            continue
        if item.get("release_state") != "released" or item["item_class"] not in (
                "Active Skill Gem", "Meta Skill Gem", "Spirit Gem"):
            continue
        name = en.get(path, item["name"])
        localized = ru.get(path, name)
        if any(text.startswith("[DNT-") for text in (item["name"], name, localized)):
            continue
        name = name.removeprefix("[DNT] ")
        if name and name not in ("UNUSED", "Removed Skill") and not name.startswith("Playtest "):
            skills[id_] = [name, localized.removeprefix("[DNT] ")]

    sprites = read(Path(__file__).with_name("skill_icons.json"))
    result["skillSprites"] = {id_: index for id_, index in sprites.items() if id_ in skills}

    by_base = result["skillsByBase"] = {}
    for category in result["categories"].values():
        for path in category["bases"]:
            grants = {skill_id(skill) for skill in items.get(path, {}).get("skills_granted", []) or []}
            if known := sorted(grants & skills.keys()):
                by_base[path] = known


def modifier_aliases(previous, current):
    by_identity = {}
    for key, mod in current.items():
        for id_ in mod["tiers"]:
            identity = (mod["affix"], tuple(mod["stats"]), id_)
            by_identity.setdefault(identity, set()).add(key)
    aliases = {}
    for key, mod in previous.get("mods", {}).items():
        if key in current:
            continue
        matches = set().union(*(by_identity.get((mod["affix"], tuple(mod["stats"]), id_), ())
                                for id_ in mod["tiers"]))
        if len(matches) == 1:
            aliases[key] = matches.pop()
    for key, target in previous.get("modifierAliases", {}).items():
        if key not in current and (mapped := aliases.get(target, target)) in current:
            aliases.setdefault(key, mapped)
    return aliases


def generate(resources, base_items, mod_export, previous_catalog):
    folder = resources / "mod_categories"
    icon_dir = Path(__file__).resolve().parents[2] / "Plugins/ItemHighlighter/resources/icons"
    waystone_icons = {path.stem for path in (icon_dir / "waystones").glob("Map*.png")}
    equipment_icons = {stat: icon for icon, stats in read(Path(__file__).with_name("equipment_icons.json")).items()
                       for stat in stats}
    locale_file = resources / "autocraft/i18n/ru.json"
    local = read(locale_file) if locale_file.is_file() else {}
    previous_categories = previous_catalog.get("categories", {}).copy()
    for category in SHIELD_SUBTYPES:
        previous_categories.setdefault(category, previous_categories.get("Shields", {}))
    index = read(folder / "base_index.min.json")
    items, mods = read(base_items), read(mod_export)
    bases_by_category = {}
    for path, category in sorted(index.items()):
        if items[path].get("release_state") != "unreleased":
            bases_by_category.setdefault(category, []).append(path)
    if (resources / "text/en/catalog.json").is_file():
        en = names(resources, "en")
    else:
        en = {path: item["name"] for path, item in items.items() if item.get("name")}
    ru = names(resources, "ru")
    ru_classes = names(resources, "ru", "itemclasses")
    class_names = {name: ru_classes[key] for key, name in names(resources, "en", "itemclasses").items()
                   if key in ru_classes} if (resources / "text/en/catalog.json").is_file() else {}
    rune_names = {item["name"]: ru[path] for path, item in items.items()
                  if path.startswith("Metadata/Items/SoulCores/") and path in ru}
    result = {"format": 2, "categories": {}}
    gear_mods = {key: mod for key, mod in mods.items() if mod["domain"] == "desecrated"
                 and mod["generation_type"] in ("prefix", "suffix") and not key.startswith("Map")
                 and mod.get("text")}
    templates = stat_translations(resources, mods)
    map_templates = stat_translations(resources, mods, "map_stat_descriptions.csd")
    tablet_templates = stat_translations(resources, mods, "tablet_stat_descriptions.csd")
    art = {path: slot for slot, path in enumerate(read(Path(__file__).with_name("base_art.json")))}
    details = result["baseDetails"] = {}
    affix_names = names(resources, "ru", "mods")
    for path in sorted(folder.glob("*.json")):
        if path.name == "base_index.min.json":
            continue
        data = read(path)
        cat = data["category"]
        # A category file can remain installed after its bases move to other classes.
        if cat not in bases_by_category:
            continue
        previous_mods = previous_categories.get(cat, {}).get("mods", {})
        entry = {"ru": local.get("categories", {}).get(cat, class_names.get(data["itemClass"], cat)),
                 "bases": {}, "mods": {}}
        result["categories"][cat] = entry
        category_templates = {"Waystones": map_templates, "Tablet": tablet_templates}.get(cat, templates)
        for base in bases_by_category[cat]:
            item = items[base]
            name = en.get(base, item["name"]).removeprefix("[DNT] ")
            entry["bases"][base] = [name, ru.get(base, name).removeprefix("[DNT] ")]
            sprite = item["visual_identity"]["dds_file"].removesuffix(".dds") + ".png"
            lines = [[], []]
            for key in item["implicits"]:
                mod = mods[key]
                if mod.get("text"):
                    text = plain_text(mod["text"])
                    lines[0].append(text)
                    lines[1].append(translated_stat(mod, templates, text))
            skills = item.get("skills_granted") or []
            if skills:
                for locale, lookup in enumerate((en, ru)):
                    skill_names = [lookup.get(skill, items[skill]["name"]).removeprefix("[DNT] ") for skill in skills]
                    heading = (("Grants skill: ", "Дарует умение: ") if len(skills) == 1
                               else ("Possible skills: ", "Возможные умения: "))
                    lines[locale].append(heading[locale] + ", ".join(skill_names))
            if description := item["properties"].get("description"):
                for locale in lines:
                    locale.append(plain_text(description))
            details[base] = [art.get(sprite, -1), (item.get("requirements") or {}).get("level") or 0,
                             ["\n".join(locale) for locale in lines], base_stats(item, mods)]
        if cat in DEFENCE_CATEGORIES:
            entry["defences"] = {base: defence_mask(items[base]) for base in entry["bases"]}
        mod_tags = {}
        for section in ("prefixes", "suffixes", "essenceOnlyPrefixes", "essenceOnlySuffixes", "runePrefixes", "runeSuffixes"):
            for mod in data.get(section, []):
                if not mod["tiers"]:
                    continue
                signature = [mod.get(k) for k in ("affix", "family", "statKeys", "raw", "rune", "radiusJewelType", "sign")]
                key = hashlib.sha256(json.dumps(signature, ensure_ascii=False).encode()).hexdigest()[:20]
                tags = mod_tags.setdefault(key, set())
                if mod.get("runeTag"):
                    tags.add(mod["runeTag"])
                rows = mod["tiers"]
                previous = previous_mods.get(key, {})
                localized_mods = local.get("mods", {})
                translated = next((localized_mods[str(t["hash32"])]["text"]
                                   for t in rows if str(t["hash32"]) in localized_mods), None)
                rune = mod.get("rune", "")
                english = mod["text"] + (" · " + rune if rune else "")
                old_english, old_russian = previous.get("text", ("", ""))
                affix = mod["affix"]
                translated_affix = {"prefix": "префикс", "suffix": "суффикс"}.get(affix, affix)
                if translated is None and old_russian and old_english != old_russian and (
                        old_english.removesuffix(" · " + affix) == english):
                    russian = old_russian.removesuffix(" · " + translated_affix)
                else:
                    if translated is None:
                        multiline = mod["text"].replace(" / ", "\n")
                        translated = translated_stat(mods[rows[0]["id"]], category_templates,
                                                     multiline).replace("\n", " / ")
                        if translated == mod["text"]:
                            translated = RU_FALLBACK.get(mod["text"], translated)
                    ru_rune = local.get("runes", {}).get(rune, rune_names.get(rune, rune))
                    russian = translated + (" · " + ru_rune if rune else "")
                text = [english, russian]
                block = entry["mods"].setdefault(key, {"text": text, "tiers": {}, "stats": mod["statKeys"], "affix": mod["affix"]})
                for t in rows:
                    ru_affix = affix_names.get(t["id"], "")
                    old_row = previous.get("tiers", {}).get(t["id"])
                    variants = local.get("affixes", {}).get(str(t["hash32"]))
                    if variants is None:
                        variants = re.findall(r"\{([^{}]+)\}", ru_affix) or [ru_affix]
                        if old_row:
                            variants.extend(old_row[2][1:])
                    names_for_tier = list(dict.fromkeys([t.get("name", ""), *(name for name in variants if name)]))
                    block["tiers"][t["id"]] = [t["tier"], t["hash32"], names_for_tier, t.get("values", [])]
        if cat == "Waystones":
            for block in entry["mods"].values():
                families = {tier_id.rstrip("0123456789") for tier_id in block["tiers"]}
                if len(families) == 1 and (family := families.pop()) in waystone_icons:
                    block["icon"] = family
            add_abyss_mods(entry, mod_tags, mods)
        elif cat == "Tablet":
            for block in entry["mods"].values():
                # Additional league levels are bookkeeping stats, not a second visible roll.
                if len(block["stats"]) == 2 and block["stats"][1].endswith("_additional_core_league_level"):
                    block["values"] = 1
                if "TowerRitualAdditionalReroll" in block["tiers"]:
                    block["text"] = ["Ritual Altars in Map allow # additional rerolls",
                                     "Дополнительные обновления наград на алтарях Ритуала на карте: #"]
                icons = {tablet_icon(tier_id) for tier_id in block["tiers"]}
                if len(icons) == 1 and (icon := icons.pop()):
                    block["icon"] = icon
        else:
            for block in entry["mods"].values():
                if block["stats"] and (icon := equipment_icons.get(block["stats"][0])):
                    block["icon"] = icon
            add_desecrated_gear(entry, items, mod_tags, gear_mods, templates, affix_names, cat)
        add_mod_pools(entry, items, mod_tags, mods)
        by_label = {}
        for mod in entry["mods"].values():
            by_label.setdefault(mod["text"][0], []).append(mod)
        for duplicates in by_label.values():
            if len(duplicates) < 2:
                continue
            for mod in duplicates:
                affix = mod["affix"]
                mod["text"][0] += " · " + affix
                mod["text"][1] += " · " + {"prefix": "префикс", "suffix": "суффикс"}.get(affix, affix)
    inventory_mods = {key: mod for key, mod in mods.items()
                      if (mod["domain"] in ("flask", "sanctum_relic", "sanctified_relic") or
                          any(row["tag"] == "fishing_rod" for row in mod["spawn_weights"]))
                      and not mod["is_essence_only"]}
    inventory_text = stat_translations(resources, inventory_mods)
    inventory_text.update(stat_translations(resources, inventory_mods, "sanctum_relic_stat_descriptions.csd"))
    add_inventory_categories(result, en, ru, items, art, inventory_mods, inventory_text, affix_names, equipment_icons)
    for path, detail in result["baseDetails"].items():
        properties = items[path]["properties"]
        defence = sum((properties.get(stat) or {}).get("max", 0) for stat in ("armour", "evasion", "energy_shield", "ward"))
        if defence:
            detail.append(defence)
    categories = result["categories"]
    add_item_implicits(categories, items, mods, resources, equipment_icons)
    add_display_units(categories, negative_display_stats(resources))
    for cat, entry in categories.items():
        previous = previous_categories.get(cat, {})
        if aliases := modifier_aliases(previous, entry["mods"]):
            entry["modifierAliases"] = aliases
    add_granted_skills(result, items, en, ru)
    result["uniqueItems"] = read(Path(__file__).with_name("unique_items.json"))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("resources", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--base-items", required=True, type=Path, help="PoE 2 base_items export in RePoE format")
    parser.add_argument("--mods", required=True, type=Path, help="PoE 2 mods export in RePoE format")
    parser.add_argument("--previous-catalog", type=Path,
                        help="Reuse translations and migrate modifier IDs from an existing catalog")
    args = parser.parse_args()
    previous = args.previous_catalog or args.output
    catalog = generate(args.resources, args.base_items, args.mods, read(previous) if previous.is_file() else {})
    args.output.write_text(json.dumps(catalog, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    cats = catalog["categories"]
    print(len(cats), "categories,", sum(len(c["bases"]) for c in cats.values()), "bases,", sum(len(c["mods"]) for c in cats.values()), "category/mod combinations")
