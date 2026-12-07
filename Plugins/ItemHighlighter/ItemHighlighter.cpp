#include "Highlighter.h"

POEFIXER_PLUGIN_INFO("ItemHighlighter", "Item Highlighter", "1.4.3", "Item Highlighter",
                     "Highlight matching items in inventory, stash and shops.")

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new items::Highlighter();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}
