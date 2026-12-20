# Item Highlighter 1.4.9

Item Highlighter draws rules over visible inventory items, the open stash tab, vendors and Ritual rewards. The plugin uses Fixer's inventory and UI services and a bundled offline catalog. Item data always comes from the Fixer SDK. No network access is required.

## Install

Close Fixer. Copy `ItemHighlighter.dll` and the matching `catalog.json` into `Fixer\Plugins\ItemHighlighter`. Start Fixer and enable Item Highlighter. For Path of Exile 2 1.0 use Fixer 398 or newer with a compatible Plugin SDK and ImGui version.

## Rules

Choose the menu language at the top of the settings panel. Select a profile and the locations to highlight. An empty profile has no active filters.

1. Add a rule and choose Boots. Optionally select individual bases, rarity and corruption.
2. Under **Modifiers**, add the movement speed prefix. The first modifier sets the required count to one. T3 includes T1, T2 and T3. The value threshold also applies when enabled.
3. Open **Highlight** to choose colours, adjust transparency and set the border width. Fill and border have independent switches. The colour samples use the same renderer as the overlay. An invisible rule lets subsequent rules match.
4. Click the pencil beside a rule title to rename it. Drag the rule by its name to the line where it should go. Drop onto a group header to place it at the top of that group. The first matching rule in display order sets the highlight. Grouped rules run in the displayed group order, then ungrouped rules. Collapsing a group keeps it active. Click the overlapping squares to duplicate a rule. The trash button asks for confirmation before removing a rule, group or profile. Disabling a group pauses its rules.

A rule shows the named unique's artwork, the selected bases or a white item type icon. Space permitting, up to three bases are visible with a count for the rest. Hover for names. Hover over a unique in the picker, on its rule icon or on the selected name to view its requirements, modifiers and any available flavour text. Desecrated modifiers appear last in each list, including search results.

Required modifiers control admission. A zero minimum ignores them. Additional modifiers switch to the second colour after their threshold is reached. Each roll can count once. Dangerous Waystone modifiers take priority over regular rules after the item filters pass. A zero danger threshold disables warnings.

The skill picker lists only grants associated with a matching base, rarity or named unique. Selecting multiple bases combines their skills. With unrestricted rarity, possible unique grants are included. Incompatible skill filters and their minimum levels are cleared when loading or editing a rule. The game must expose a granted gem through Fixer for a match. Some weapon abilities documented by implicit display stats may not return a gem. The catalog contains 637 skill IDs for lookup, including skills outside the eligible item pools. It currently maps 206 distinct bilingual skill labels to item filters.

The advanced filters cover granted skills, item and character levels and free affixes where supported. The free-slot check needs an identified magic or rare item. Unidentified items expose only their implicit rolls to the matcher.

## Data coverage

The build embeds `resources/icons.png` and `resources/uniques.png` in the DLL. The first sheet contains item and skill art from the project's original atlases, supplemented with [PoE2DB](https://poe2db.tw/us/Skill_Gems) images matching [ExileData](https://data.exiledata.dev/index.json) paths. Each slot is 40 pixels square, with 40 columns. Slot references are stored in the matching catalog. League mechanics use the relevant atlas symbols. Desecrated affixes use Abyss. The UI remains usable if Direct3D is unavailable. Some missing Russian strings have local translations.

The second sheet uses 25 columns of 64-pixel tiles. It contains 448 original unique images and 66 additional images from [PoE2DB](https://poe2db.tw/us/Unique_item), starting at slot 1320. White category silhouettes follow at slot 1834, in the order of the 32-unit vector paths in `tools/catalog/type-icons.json`. All 514 unique items have bilingual details. 448 also include flavour text. Use the matching format 6 catalog with this build.

The offline snapshot combines Fixer tables with the project's existing ExileData and PoE2DB data. It covers 1,955 bases in 40 categories, 2,755 regular and implicit groups, 7,463 tier records and 514 unique items. These numbers describe the packaged snapshot. New game content and some unique variants may be missing.

Search for a unique in English or Russian, or select **Any** to match any unique. Existing profiles retain previously entered names. The catalog matches known names and aliases against the item's base. The modifier picker offers groups available on at least one selected base. When matching an item, its own pool applies. An unknown base uses its folder or the general category. Explicit conditions copied from Fixer can match outside catalog pools.

Right-click the **Modifiers** tab to open a snapshot from the enabled inventory scopes. Enable **Show other types and bases** to investigate exclusions. The report checks the active rule and list order, and distinguishes missing modifiers, tier limits and insufficient values. Reopen the item to refresh its values. Unrecognized rolls are marked. Selecting one stores the source and ID, with a hash or stat fallback where available. Values for these conditions are raw SDK numbers. A new tier with a different ID requires another selection.

Every 30 seconds while settings are open, the plugin compares four Fixer resource groups against the local manifest. The game window supplied by the SDK locates the active client's Steam manifest using a query-only process handle. Only a nonzero installed build ID is compared with the catalog target. A pending download, standalone client or inaccessible manifest can leave this unknown. A matching build is a version check, not proof of complete coverage. Changes trigger a warning, with no automatic downloads.

## Profiles

Profiles live in `config\profiles.json`. Older global styles are copied into each existing rule. The original file is backed up before the first write. Saved exact conditions from 1.5.0 remain valid. Missing groups are listed under **Unavailable mods**. Replace these using a visible item.

**Misc → Import / export** transfers the full configuration and backs up the current settings before replacement. **Misc → The Well of Souls** enables labels beside revealed choices. T2 is a tier from Fixer. T2* is a fallback from the exact base and modifier in the local catalog. T? means the tier is unknown. A named offering displays Ulaman, Amanamu or Kurgal, plus the Fixer tier when available. The name describes the modifier family and cannot establish whether an Omen was used. Missing or conflicting slots stay blank.

## Build and update

Build from an x64 Developer PowerShell with MSVC v143, a Windows SDK and the matching [Fixer SDK and ImGui sources](https://github.com/POEFixer/ExamplePlugin). See the [Fixer development guide](https://github.com/POEFixer/FixerWiki/wiki/Plugin-Development-Guide).

```powershell
.\build.ps1 -Sdk 'C:\SDK\ExamplePlugin\POEFixer'
```

The build produces the DLL and catalog in `build\1.4.9`. Visual Studio uses the Release x64 configuration of `ItemHighlighter.sln` and writes to `build\vs`. Set `FixerSdk` or place the SDK in the repository's `POEFixer` folder.

Use Python 3.10+ to reconcile the bundled snapshot with a read-only Fixer installation. The existing catalog supplies the extended data. Pass `--snapshot PATH` for another reviewed snapshot. If groups, tiers or bases change, review the extension data and its pools before regenerating. Set `--steam-build ID` to update the target after review. The generator does not download new ExileData or PoE2DB exports. Rebuild after updating the catalog.

```powershell
python tools/catalog/make_catalog.py 'C:\Fixer\Resources' Plugins/ItemHighlighter/catalog.json
python tools/catalog/check_catalog.py 'C:\Fixer\Resources' Plugins/ItemHighlighter/catalog.json
```

To additionally check the ExileData export, pass `--exile DIR` to the checker. The directory must contain `base_items.min.json`, `skill_gems.min.json` and `mods.min.json` from the same version. The bundled snapshot was checked against 1.0.0.5.3.
