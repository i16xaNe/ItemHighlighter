# Item Highlighter

Current version **1.4.8** · [Release history](https://github.com/i16xaNe/ItemHighlighter/releases)

Item Highlighter draws a coloured border around matching items in your inventory, the open stash tab and the active **Buy or Sell** tab at an NPC vendor. You can scan a whole tab without hovering over each item. The plugin supports English and Russian.

## Install

For Path of Exile 2 1.0, use Fixer **398** or newer.

1. In Fixer, open **Plugins → Plugin Manager → Add from GitHub**.
2. Paste `https://github.com/i16xaNe/ItemHighlighter` and click **Add**.
3. Enable **Item Highlighter**. Plugin Manager also handles updates.

For a manual install, close Fixer and download [ItemHighlighter.zip](https://github.com/i16xaNe/ItemHighlighter/releases/latest/download/ItemHighlighter.zip). Open the `Plugins` folder inside the ZIP and copy `ItemHighlighter` into your `Fixer\Plugins` folder. Restart Fixer and enable the plugin.

## Your first rule

A new profile starts empty. To find boots with movement speed, create this rule.

1. Open **Rules → + Add rule** and set **Item type** to **Boots**.
2. Under **Prefixes**, add the movement speed modifier and set its role to **Required**.
3. Set **Minimum required** to **1**. Choose **T3** to match T3, T2 and T1, or leave the tier at **Any** to match every tier.
4. Open **Display** and choose where the profile applies. Matching boots get the rule’s main colour.

## Rule settings

Right-click a rule and choose **Duplicate rule**. The copy appears below the original in the same group. It has its own filters, colours and ranking criteria. The first matching rule wins, so adjust overlapping copies before using both.

In **Display**, adjust the border width from 0 to 10 px. The default is 2.4 px. Set it to 0 to hide the border. Fill and border transparency can be adjusted separately.

To match any two of three Ritual Tablet suffixes, select **Tablet** and the **Ritual Tablet** base. Add the three suffixes as **Required** and set **Minimum required** to **2**. A rare tablet can have at most two suffixes.

- **Item filters** — choose an item type, bases, rarity and corruption status. Search for bases, including Runeforged variants, in either English or Russian. For crafting, set the minimum number of free prefixes or suffixes. On supported equipment, you can also filter by item level and character level.
- **Modifiers** — choose prefixes, suffixes or implicits and set a minimum tier or roll where available. Hover a tier to see the roll range. **Minimum required** controls whether an item qualifies. **Minimum additional** controls when it gets the second colour. A Vaal Orb icon marks corrupted implicits.
- **Unique items** — select **Unique** rarity and a named item to see its modifiers. On supported jewels you can select the specific passive or skill you want.
- **Granted skills** — on Fixer **395 or newer**, you can filter an item by the skill it grants. Set a minimum base skill level from 1 to 20, or leave it at 0 to accept any level of that skill.
- **Waystones** — choose the tiers you want and mark dangerous modifiers. When the configured number of dangerous mods matches, the warning colour takes priority.
- **Best item** — mark the best visible match for a rule with a star. Choose modifiers or groups to compare by value or tier. If two items tie, the next criterion decides.

Each profile can hold several rules. In **Display**, adjust fill and border transparency separately or switch the menu language. Profiles are saved in `Plugins\ItemHighlighter\config\profiles.json`.

To share or move your configuration, open **Profiles → Import / export** and select **Copy key**. On the other installation, paste the key and select **Import key**. The key includes every profile and plugin setting. Import saves a dated backup in the plugin's `config` folder before replacing the current configuration.

On Fixer **396 or newer**, enable **Misc → The Well of Souls → Show modifier tiers** to see the game's advanced-tooltip tier beside each revealed option.

## Build from source

1. Install Visual Studio 2022 with **Desktop development with C++**, MSVC v143 and a Windows SDK.
2. Prepare a `POEFixer` SDK directory containing `plugin_sdk\` and `imgui\`. Use Fixer 396 or newer headers and the matching ImGui sources. See the [Fixer SDK example](https://github.com/POEFixer/ExamplePlugin).
3. From an x64 Developer PowerShell, run the following command at the repository root.

```powershell
.\build.ps1 -Sdk 'C:\SDK\ExamplePlugin\POEFixer'
```

The build writes `ItemHighlighter.dll` and `catalog.json` to `build\1.4.8\`. To build in Visual Studio, set `FixerSdk` to your SDK directory or place the SDK at `POEFixer\` in the repository root. Open `ItemHighlighter.sln` and build **Release | x64**. The output is in `build\vs\`.

<details>
<summary>Updating the item catalog</summary>

The catalog uses the item-class modifier tables and translations from Fixer and two RePoE-format files from ExileData, [base_items.min.json](https://data.exiledata.dev/poe2/latest/base_items.min.json) and [mods.min.json](https://data.exiledata.dev/poe2/latest/mods.min.json). Use matching game data for all three inputs. The generator uses Fixer’s English base names when its English text pack is installed and falls back to the export otherwise.

```powershell
python .\tools\catalog\make_catalog.py 'C:\Fixer\Resources' .\Plugins\ItemHighlighter\catalog.json --base-items .\base_items.min.json --mods .\mods.min.json
python .\tools\catalog\check_catalog.py 'C:\Fixer\Resources' .\Plugins\ItemHighlighter\catalog.json --base-items .\base_items.min.json --mods .\mods.min.json
```

Unique item data and skill artwork come from [PoE2DB](https://poe2db.tw/us/Unique_item). The catalog also retains five older entries for saved rules. Items without dedicated artwork use the base or class icon. Some random or unverified modifiers can only be viewed in the tooltip.

</details>
