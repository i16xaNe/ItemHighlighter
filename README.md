# Item Highlighter

Item Highlighter is a Windows x64 plugin for PoE 2 Fixer. It highlights items that match your active profile in the inventory, stash, and vendor windows. It supports English and Russian in the game and settings.

Set rarity to **Unique** to choose a named item and filter its rolls. The catalog pairs [PoE2DB unique items](https://poe2db.tw/us/Unique_item) with modifier IDs from [RePoE](https://repoe-fork.github.io/).

On Fixer 395 or newer, **Granted skill** filters by the skill an item grants. Set a minimum base skill level up to 20, or leave it at 0 to ignore the level. Skill icons are from [PoE2DB](https://poe2db.tw/us/Skill_Gems).

## Install

In Fixer, open **Plugins → Plugin Manager → Add from GitHub**, paste `https://github.com/i16xaNe/ItemHighlighter`, and click **Add**. For a manual install, close Fixer and extract [ItemHighlighter.zip](https://github.com/i16xaNe/ItemHighlighter/releases/latest/download/ItemHighlighter.zip) into the Fixer folder. Profiles are stored in `Plugins\ItemHighlighter\config\profiles.json`.

## Build

Use the x64 Developer PowerShell for Visual Studio 2022 with MSVC and the Windows SDK. Pass a `POEFixer` folder from the [Fixer SDK example](https://github.com/POEFixer/ExamplePlugin) with SDK headers from Fixer 395 or newer and the matching ImGui sources.

```powershell
.\build.ps1 -Sdk 'C:\SDK\ExamplePlugin\POEFixer'
```

The script writes the DLL and catalog to `build/<plugin-version>/`. Use `-Out` to choose another folder.

To build in Visual Studio 2022, set the `FixerSdk` environment variable to the same SDK folder before opening `ItemHighlighter.sln`. Alternatively, place the SDK in `POEFixer/` at the repository root. Build **Release | x64** to write the DLL and catalog to `build/vs/`.

## Project layout

- `Plugins/ItemHighlighter/ItemHighlighter.cpp` registers the plugin with Fixer.
- `Plugins/ItemHighlighter/src/` contains the plugin lifecycle, profiles, item catalog and rule matching.
- `src/game/` inside the plugin reads inventory data and applies rules to visible items.
- `src/ui/` inside the plugin draws the overlay, settings, pickers and rule editors.
- `Plugins/ItemHighlighter/resources/icons/` holds the artwork embedded in the DLL. Third-party headers live in `Plugins/ItemHighlighter/lib/`.
- `tools/catalog/` contains the generator and its input data.

To regenerate the bundled catalog, use Fixer's resources and the PoE 2 `base_items.min.json` and `mods.min.json` exports from [RePoE](https://repoe-fork.github.io/).

```powershell
python .\tools\catalog\make_catalog.py 'C:\Fixer\Resources' .\Plugins\ItemHighlighter\catalog.json --base-items .\base_items.min.json --mods .\mods.min.json
```
