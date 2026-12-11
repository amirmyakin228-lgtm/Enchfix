// ===========================================================================
// ForgeWindow.cpp
// Dear ImGui window for Enchantment Forge:
//   - Base Item Selector:
//       1) Random Item by Category (Sword, Dagger, Bow, Body Armor, Ring, etc.)
//       2) Specific Item Browser & Search (AddItemMenu style across all mods)
//       3) Equipped Gear Capture
//   - 5 Interactive Enchantment Slots with Live Descriptions & Sliders
//   - Strict Weapon vs Armor/Jewelry Enchantment Compatibility Lock
//   - Searchable Enchantment Catalog with Inline Descriptions & Tooltips
//   - Instant Native C++ Item Forging
// ===========================================================================

#include "UI/ForgeWindow.h"
#include "State/ForgeState.h"
#include "Papyrus/PapyrusBridge.h"
#include "UI/D3D11Hook.h"

#include <SKSE/SKSE.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <mutex>

namespace EF::UI
{
    // Scales a size tuned for 13px text at 1080p to the current UI scale / font
    static inline float S(float a_px) noexcept { return a_px * GetUIScale(); }

    static void DispatchBridgeTask()
    {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([]() { EF::Papyrus::PollAndDispatch(); });
        }
    }

    namespace Color
    {
        static constexpr ImVec4 kHeader      { 0.85f, 0.55f, 0.10f, 1.00f };
        static constexpr ImVec4 kHeaderHover { 0.95f, 0.68f, 0.22f, 1.00f };
        static constexpr ImVec4 kAccent      { 0.98f, 0.75f, 0.15f, 1.00f };
        static constexpr ImVec4 kForgeBtn    { 0.82f, 0.22f, 0.10f, 1.00f };
        static constexpr ImVec4 kForgeBtnH   { 0.96f, 0.32f, 0.16f, 1.00f };
        static constexpr ImVec4 kSlotActive  { 0.18f, 0.48f, 0.22f, 0.45f };
        static constexpr ImVec4 kSlotEmpty   { 0.18f, 0.18f, 0.18f, 0.45f };
        static constexpr ImVec4 kDanger      { 0.90f, 0.25f, 0.25f, 1.00f };
        static constexpr ImVec4 kSuccess     { 0.30f, 0.92f, 0.42f, 1.00f };
        static constexpr ImVec4 kText        { 0.94f, 0.92f, 0.88f, 1.00f };
        static constexpr ImVec4 kSubText     { 0.68f, 0.66f, 0.60f, 1.00f };
    }

    static const char* kItemCategoryNames[] = {
        "All Categories",
        "Swords (1H)",
        "Daggers",
        "War Axes (1H)",
        "Maces (1H)",
        "Greatswords (2H)",
        "Battleaxes & Warhammers (2H)",
        "Bows",
        "Crossbows",
        "Staves",
        "Body Armor / Cuirass",
        "Helmets & Hoods",
        "Gauntlets & Gloves",
        "Boots & Shoes",
        "Shields",
        "Rings",
        "Amulets & Necklaces",
        "Cloaks, Backpacks & Accessories"
    };

    static const char* kEffectCategoryNames[] = {
        "All Compatible Enchantments (Traditional + In-Game)",
        "Traditional Weapon Enchantments",
        "Traditional Armor Stats & Regen",
        "Traditional Armor Skills (Combat / Magic / Crafting / Stealth)",
        "Traditional Resistances & Utility (Muffle / Waterbreathing / etc.)",
        "Special Abilities (Speed / Cooldowns)",
        "All Loaded In-Game & Modded Enchantments"
    };


    static void DrawBaseItemSelector(ForgeState& state)
    {
        ImGui::TextColored(Color::kHeader, "1. Select Target Item");
        ImGui::SameLine();
        if (state.targetHasType)
        {
            ImGui::TextColored(Color::kAccent, "  Current: %s  [%s]",
                state.targetBaseName.c_str(),
                state.targetIsWeapon ? "WEAPON" : "ARMOR / JEWELRY");
        }
        else
        {
            ImGui::TextColored(Color::kAccent, "  Current: %s", state.targetBaseName.c_str());
        }

        if (ImGui::BeginTabBar("##BaseItemTabs"))
        {
            // ---------------------------------------------------------------
            // TAB 1: RANDOM ITEM BY CATEGORY
            // ---------------------------------------------------------------
            if (ImGui::BeginTabItem("Random by Category"))
            {
                ImGui::TextColored(Color::kSubText, "Click any category to pick a random item of that type:");

                auto rollBtn = [&](const char* label, ItemCategory cat, float width) {
                    bool isCurrentCat = (state.randomCategoryMode == cat);
                    if (isCurrentCat)
                        ImGui::PushStyleColor(ImGuiCol_Button, { 0.25f, 0.60f, 0.25f, 1.0f });

                    if (ImGui::Button(label, { width, S(26.f) }))
                    {
                        state.EnforceTargetType(IsWeaponCategory(cat));
                        state.targetFromEquipped = false;
                        state.replaceEquipped    = false;
                        state.randomCategoryMode = cat;
                        state.pendingRandomCat   = static_cast<int>(cat);
                        state.pendingRandomRoll  = true;
                        DispatchBridgeTask();
                    }

                    if (isCurrentCat)
                        ImGui::PopStyleColor();
                };

                float avail = ImGui::GetContentRegionAvail().x;
                float w4    = (avail - 24.f) * 0.25f;

                ImGui::TextColored(Color::kAccent, "Weapons (Uses Weapon Enchantments):");
                rollBtn("Random Sword",       ItemCategory::Sword,              w4); ImGui::SameLine();
                rollBtn("Random Dagger",      ItemCategory::Dagger,             w4); ImGui::SameLine();
                rollBtn("Random War Axe",     ItemCategory::WarAxe,             w4); ImGui::SameLine();
                rollBtn("Random Mace",        ItemCategory::Mace,               w4);

                rollBtn("Random Greatsword",  ItemCategory::Greatsword,         w4); ImGui::SameLine();
                rollBtn("Random Battleaxe",   ItemCategory::BattleaxeWarhammer, w4); ImGui::SameLine();
                rollBtn("Random Bow",         ItemCategory::Bow,                w4); ImGui::SameLine();
                rollBtn("Random Crossbow",    ItemCategory::Crossbow,           w4);

                ImGui::Spacing();
                ImGui::TextColored(Color::kAccent, "Armor & Jewelry (Uses Armor / Constant Enchantments):");
                rollBtn("Random Body Armor",  ItemCategory::BodyArmor,          w4); ImGui::SameLine();
                rollBtn("Random Helmet",      ItemCategory::Helmet,             w4); ImGui::SameLine();
                rollBtn("Random Gauntlets",   ItemCategory::Gauntlets,          w4); ImGui::SameLine();
                rollBtn("Random Boots",       ItemCategory::Boots,              w4);

                float w4_acc = (avail - 24.f) * 0.25f;
                rollBtn("Random Shield",      ItemCategory::Shield,               w4_acc); ImGui::SameLine();
                rollBtn("Random Ring",        ItemCategory::Ring,                 w4_acc); ImGui::SameLine();
                rollBtn("Random Amulet",      ItemCategory::Amulet,               w4_acc); ImGui::SameLine();
                rollBtn("Random Accessory",   ItemCategory::AccessoriesAndCloaks, w4_acc);

                ImGui::Spacing();
                ImGui::Checkbox("Spawn a new random item from this category every time I click FORGE", &state.rollRandomOnForge);

                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------------
            // TAB 2: SEARCH SPECIFIC ITEM (ADDITEMMENU STYLE)
            // ---------------------------------------------------------------
            if (ImGui::BeginTabItem("Search Specific Item (AddItemMenu)"))
            {
                float avail = ImGui::GetContentRegionAvail().x;
                ImGui::SetNextItemWidth(avail * 0.45f);
                ImGui::InputTextWithHint("##itemSearch", "Search items (e.g. Daedric, Ebony, Ring, Katana)...",
                                         state.itemSearchBuf, sizeof(state.itemSearchBuf));
                ImGui::SameLine();
                ImGui::SetNextItemWidth(avail * 0.38f);
                ImGui::Combo("##itemCat", &state.itemCategoryFilter, kItemCategoryNames, IM_ARRAYSIZE(kItemCategoryNames));
                ImGui::SameLine();
                if (ImGui::SmallButton("Clear"))
                {
                    state.itemSearchBuf[0]   = '\0';
                    state.itemCategoryFilter = 0;
                }

                // Filter items
                std::vector<const CatalogItem*> filtered;
                filtered.reserve(256);
                std::string_view query(state.itemSearchBuf);
                ItemCategory catFilter = static_cast<ItemCategory>(state.itemCategoryFilter);

                for (const auto& item : state.allItems)
                {
                    if (catFilter != ItemCategory::All && item.category != catFilter)
                        continue;
                    if (!query.empty() && !CaseInsensitiveContains(item.name, query) &&
                        !CaseInsensitiveContains(item.pluginName, query))
                        continue;
                    filtered.push_back(&item);
                }

                ImGui::TextColored(Color::kSubText, "Showing %zu matching items (click any item to select):", filtered.size());

                ImGui::BeginChild("##ItemBrowserList", { 0.f, S(165.f) }, true);
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(filtered.size()));
                while (clipper.Step())
                {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
                    {
                        const auto* ci = filtered[row];
                        bool isSelected = (state.targetBaseFormID == ci->formID);

                        ImGui::PushID(static_cast<int>(ci->formID));
                        char line[256];
                        snprintf(line, sizeof(line), "%s   [%s | %s]",
                                 ci->name.c_str(),
                                 kItemCategoryNames[static_cast<int>(ci->category)],
                                 ci->pluginName.c_str());

                        if (ImGui::Selectable(line, isSelected))
                        {
                            int cleared = state.EnforceTargetType(ci->isWeapon);
                            state.targetBaseFormID   = ci->formID;
                            state.targetBaseName     = ci->name + " (" + ci->pluginName + ")";
                            state.randomCategoryMode = ItemCategory::All;
                            state.rollRandomOnForge  = false;
                            state.targetFromEquipped = false;
                            state.replaceEquipped    = false;
                            state.targetHasBaseEnchantment = ci->hasBaseEnchant;
                            if (cleared > 0)
                            {
                                state.SetResult("Selected " + ci->name + " (cleared " +
                                    std::to_string(cleared) + " incompatible enchantment slot(s)).");
                            }
                            else
                            {
                                state.SetResult("Selected item: " + ci->name);
                            }
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();

                ImGui::EndTabItem();
            }

            // ---------------------------------------------------------------
            // TAB 3: EQUIPPED GEAR (ALL MODDED & VANILLA ITEMS)
            // ---------------------------------------------------------------
            if (ImGui::BeginTabItem("Use Equipped Gear"))
            {
                if (state.equippedItems.empty() && !state.pendingRefreshEquipped)
                {
                    state.pendingRefreshEquipped = true;
                    DispatchBridgeTask();
                }

                ImGui::TextColored(Color::kSubText, "Select ANY item your character is currently wearing (including left hand rings, capes, earrings, & modded gear):");

                // Filter & Refresh bar
                float availWidth  = ImGui::GetContentRegionAvail().x;
                float refreshBtnW = S(120.0f);
                ImGui::SetNextItemWidth(availWidth - refreshBtnW - 8.0f);
                ImGui::InputTextWithHint("##equippedFilter", "Filter equipped items by name, slot, or mod...", state.equippedSearchBuf, sizeof(state.equippedSearchBuf));
                ImGui::SameLine();
                if (ImGui::Button("Refresh List", { refreshBtnW, 0.0f }))
                {
                    state.pendingRefreshEquipped = true;
                    DispatchBridgeTask();
                }

                // Child scroll area for equipped items
                ImGui::BeginChild("##equippedListChild", { 0.0f, S(155.0f) }, true);
                if (state.equippedItems.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextColored(Color::kSubText, "  Scanning equipped gear... If empty, click 'Refresh List' above or ensure you are in-game.");
                }
                else
                {
                    std::string filter = state.equippedSearchBuf;
                    std::transform(filter.begin(), filter.end(), filter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

                    int shownCount = 0;
                    for (const auto& item : state.equippedItems)
                    {
                        if (!filter.empty())
                        {
                            std::string lowerName = item.name;
                            std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            std::string lowerSlot = item.slotLabel;
                            std::transform(lowerSlot.begin(), lowerSlot.end(), lowerSlot.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            std::string lowerMod = item.pluginName;
                            std::transform(lowerMod.begin(), lowerMod.end(), lowerMod.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

                            if (lowerName.find(filter) == std::string::npos &&
                                lowerSlot.find(filter) == std::string::npos &&
                                lowerMod.find(filter) == std::string::npos)
                            {
                                continue;
                            }
                        }

                        shownCount++;
                        ImGui::PushID(static_cast<int>(item.formID));

                        bool isSelected = (state.targetBaseFormID == item.formID);
                        if (isSelected)
                        {
                            ImGui::PushStyleColor(ImGuiCol_Border, Color::kAccent);
                        }

                        // Select button
                        if (ImGui::Button(isSelected ? "SELECTED" : "Select", { S(75.0f), S(24.0f) }))
                        {
                            state.targetBaseFormID   = item.formID;
                            state.targetBaseName     = item.name + " (" + item.pluginName + ")";
                            state.randomCategoryMode = ItemCategory::All;
                            state.rollRandomOnForge  = false;
                            state.targetFromEquipped = true;
                            state.targetHasBaseEnchantment = item.hasBaseEnchant;
                            int cleared = state.EnforceTargetType(item.isWeapon);
                            if (cleared > 0)
                            {
                                state.SetResult("Selected equipped: " + item.name +
                                    " (cleared " + std::to_string(cleared) + " incompatible slot(s)).");
                            }
                            else
                            {
                                state.SetResult("Selected equipped: " + item.name);
                            }
                        }
                        if (isSelected)
                        {
                            ImGui::PopStyleColor();
                        }

                        ImGui::SameLine();
                        // Item Name
                        if (isSelected)
                            ImGui::TextColored(Color::kAccent, "%s", item.name.c_str());
                        else
                            ImGui::Text("%s", item.name.c_str());

                        ImGui::SameLine();
                        // Slot Label badge
                        ImGui::TextColored(ImVec4(0.40f, 0.80f, 1.00f, 1.00f), "[%s]", item.slotLabel.c_str());

                        ImGui::SameLine();
                        // Type badge
                        if (item.isWeapon)
                            ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.35f, 1.00f), "[Weapon]");
                        else
                            ImGui::TextColored(ImVec4(0.50f, 0.90f, 0.50f, 1.00f), "[Armor/Accessory]");

                        ImGui::SameLine();
                        // Plugin source
                        ImGui::TextColored(Color::kSubText, "(%s)", item.pluginName.c_str());

                        if (item.isEnchanted && !item.enchantName.empty())
                        {
                            ImGui::SameLine();
                            ImGui::TextColored(ImVec4(0.85f, 0.65f, 1.00f, 0.90f), "[Ench: %s]", item.enchantName.c_str());
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Extract"))
                            {
                                state.pendingExtract       = true;
                                state.pendingExtractFormID = item.formID;
                                DispatchBridgeTask();
                            }
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("Copy this item's enchantments into the selected slot (and the next free ones).\nSelect another slot and extract again to combine enchantments.");
                        }

                        ImGui::PopID();
                    }

                    if (shownCount == 0 && !filter.empty())
                    {
                        ImGui::TextColored(Color::kSubText, "  No equipped items matched filter '%s'.", filter.c_str());
                    }
                }
                ImGui::EndChild();

                // Re-enchant in place (only meaningful for an item picked from this tab)
                if (state.targetFromEquipped)
                {
                    ImGui::Checkbox("Re-enchant this item in place instead of creating a copy", &state.replaceEquipped);
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::BeginTooltip();
                        ImGui::PushTextWrapPos(S(420.f));
                        ImGui::TextUnformatted("Replaces the enchantment on the item you are wearing. Tempering, poison and other data are kept. "
                                               "Its old enchantment is removed. Leave the name field empty to keep its current name.");
                        ImGui::PopTextWrapPos();
                        ImGui::EndTooltip();
                    }
                }

                // Quick buttons for vanilla slots below
                if (ImGui::CollapsingHeader("Quick Slot Buttons (Vanilla Slots)"))
                {
                    float avail = ImGui::GetContentRegionAvail().x;
                    float w3    = (avail - 16.f) / 3.f;

                    auto capBtn = [&](const char* label, int slotCode) {
                        if (ImGui::Button(label, { w3, S(24.f) }))
                        {
                            state.pendingBaseCapture = true;
                            state.pendingBaseSlot    = slotCode;
                            DispatchBridgeTask();
                        }
                    };

                    capBtn("Right Hand Weapon", 0); ImGui::SameLine();
                    capBtn("Left Hand / Shield",1); ImGui::SameLine();
                    capBtn("Body Armor",        2);

                    capBtn("Helmet / Hood",     3); ImGui::SameLine();
                    capBtn("Ring (Right Hand)", 4); ImGui::SameLine();
                    capBtn("Amulet",            5);

                    capBtn("Gauntlets / Gloves",6); ImGui::SameLine();
                    capBtn("Boots / Shoes",     7); ImGui::SameLine();
                    capBtn("Equipped Shield",   8);
                }

                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }
    }

    static void DrawSlotCard(int index, ForgeState& state)
    {
        auto& slot      = state.slots[index];
        bool isActive   = slot.active && (slot.effectFormID != 0 || !slot.label.empty());
        bool isSelected = (state.selectedSlot == index);

        ImVec4 bgCol = isActive ? Color::kSlotActive : Color::kSlotEmpty;
        ImVec2 cardSize{ ImGui::GetContentRegionAvail().x, S(62.f) };

        ImGui::PushID(index);

        if (isSelected)
            ImGui::PushStyleColor(ImGuiCol_Border, Color::kAccent);
        else
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.32f, 0.32f, 0.32f, 0.6f));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, bgCol);
        ImGui::BeginChild("##slot", cardSize, true, ImGuiWindowFlags_NoScrollbar);

        char header[64];
        snprintf(header, sizeof(header), "Slot %d %s", index + 1, isSelected ? "[EDITING]" : "");
        if (ImGui::Selectable(header, isSelected, ImGuiSelectableFlags_None, { S(118.f), 0.f }))
            state.selectedSlot = index;

        if (isActive)
        {
            std::string liveDesc = FormatEffectDescription(slot.rawDesc, slot.magnitude, slot.duration);
            ImGui::SameLine();
            ImGui::TextColored(Color::kAccent, "%s", slot.label.c_str());
            if (!liveDesc.empty())
            {
                ImGui::SameLine();
                ImGui::TextColored(Color::kText, " - %s", liveDesc.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", liveDesc.c_str());
            }

            float avail = ImGui::GetContentRegionAvail().x;
            const float maxMag = state.MaxMagnitudeFor(slot);
            const int   maxDur = state.MaxDurationFor(slot);

            if (slot.noMagnitude)
            {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Color::kSubText, "No power setting (on/off effect)");
            }
            else
            {
                ImGui::SetNextItemWidth(avail * (slot.noDuration ? 0.84f : 0.55f));
                ImGui::SliderFloat("##mag", &slot.magnitude, 1.f, maxMag, "Power: %.0f",
                                   maxMag > 2000.f ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None);
            }

            if (!slot.noDuration)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(avail * 0.28f);
                ImGui::SliderInt("##dur", &slot.duration, 0, maxDur, "Dur: %ds");
            }
            else if (slot.noMagnitude)
            {
                ImGui::SameLine();
                ImGui::TextColored(Color::kSubText, "  |  Constant while equipped");
            }
            state.ClampSlot(slot);

            ImGui::SameLine();
            if (ImGui::SmallButton("Clear"))
            {
                slot = Slot{};
                state.selectedSlot = index;
            }
        }
        else
        {
            ImGui::SameLine();
            ImGui::TextColored(Color::kSubText, " <Empty - click any compatible enchantment below to assign>");
        }

        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::PopID();
    }

    static void DrawEffectPicker(ForgeState& state)
    {
        ImGui::TextColored(Color::kHeader, "3. Search & Pick Enchantments  (Assigning to Slot %d)", state.selectedSlot + 1);
        if (state.targetHasType)
        {
            ImGui::SameLine();
            if (state.targetIsWeapon)
                ImGui::TextColored(Color::kSuccess, "  [WEAPON MODE: Showing Weapon Enchantments Only]");
            else
                ImGui::TextColored(Color::kSuccess, "  [ARMOR/JEWELRY MODE: Showing Armor Enchantments Only]");
        }

        float avail = ImGui::GetContentRegionAvail().x;
        ImGui::SetNextItemWidth(avail * 0.46f);
        ImGui::InputTextWithHint("##effSearch", "Search by name or effect (e.g. Smithing, Fire, Bow, Carry, Silent)...",
                                 state.effectSearchBuf, sizeof(state.effectSearchBuf));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(avail * 0.42f);
        ImGui::Combo("##effCat", &state.selectedCategory, kEffectCategoryNames, IM_ARRAYSIZE(kEffectCategoryNames));
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset##eff"))
        {
            state.effectSearchBuf[0] = '\0';
            state.selectedCategory   = 0;
        }

        std::vector<const CatalogEffect*> filtered;
        filtered.reserve(256);
        std::string_view query(state.effectSearchBuf);
        EffectCategory catFilter = static_cast<EffectCategory>(state.selectedCategory);

        for (const auto& ce : state.allEffects)
        {
            // Strict compatibility lock: never allow weapon enchantments on armor or vice versa!
            if (state.targetHasType && ce.isWeapon != state.targetIsWeapon)
                continue;

            if (catFilter != EffectCategory::All && ce.category != catFilter)
                continue;
            if (!query.empty() &&
                !CaseInsensitiveContains(ce.name, query) &&
                !CaseInsensitiveContains(ce.description, query) &&
                !CaseInsensitiveContains(ce.sourceInfo, query))
            {
                continue;
            }
            filtered.push_back(&ce);
        }

        ImGui::TextColored(Color::kSubText, "Showing %zu compatible enchantments (hover for full details, click to assign to Slot %d):",
                           filtered.size(), state.selectedSlot + 1);

        ImGui::BeginChild("##EffectCatalogList", { 0.f, S(220.f) }, true);
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                const auto* ce = filtered[row];
                ImGui::PushID(static_cast<int>(ce->formID) ^ (row << 16));

                std::string formattedDesc = FormatEffectDescription(ce->description, ce->defaultMag, ce->defaultDur);

                char line[512];
                if (!formattedDesc.empty())
                {
                    snprintf(line, sizeof(line), "%s  -  %s   [%s]",
                             ce->name.c_str(),
                             formattedDesc.c_str(),
                             ce->sourceInfo.c_str());
                }
                else
                {
                    snprintf(line, sizeof(line), "%s   [%s | Default: %.0f]",
                             ce->name.c_str(),
                             ce->sourceInfo.c_str(),
                             ce->defaultMag);
                }

                if (ImGui::Selectable(line, false))
                {
                    if (!state.targetHasType)
                    {
                        state.EnforceTargetType(ce->isWeapon);
                    }

                    auto& slot        = state.slots[state.selectedSlot];
                    slot.label        = ce->name;
                    slot.rawDesc      = ce->description;
                    slot.magnitude    = ce->defaultMag > 0.f ? ce->defaultMag : 25.f;
                    slot.duration     = ce->defaultDur;
                    slot.area         = 0;
                    slot.effectFormID = ce->formID;
                    slot.isWeapon     = ce->isWeapon;
                    slot.active       = true;
                    slot.defaultMag   = slot.magnitude;
                    slot.defaultDur   = ce->defaultDur;
                    slot.noDuration   = ce->noDuration;
                    slot.noMagnitude  = ce->noMagnitude;
                    state.ClampSlot(slot);

                    // Automatically advance to the next empty slot for fast multi-enchanting!
                    for (int n = 0; n < 5; ++n)
                    {
                        int candidate = (state.selectedSlot + 1 + n) % 5;
                        if (!state.slots[candidate].active)
                        {
                            state.selectedSlot = candidate;
                            break;
                        }
                    }
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(S(420.f));
                    ImGui::TextColored(Color::kAccent, "%s", ce->name.c_str());
                    ImGui::TextColored(Color::kSubText, "Type: %s  |  Source: %s",
                        ce->isWeapon ? "Weapon (On-Hit)" : "Armor & Jewelry (Constant Effect)",
                        ce->sourceInfo.c_str());
                    if (!formattedDesc.empty())
                    {
                        ImGui::Separator();
                        ImGui::TextColored(Color::kText, "%s", formattedDesc.c_str());
                    }
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }

                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }

    static void DrawPresetsRow(ForgeState& state)
    {
        if (!ImGui::CollapsingHeader("Presets (save / load enchantment sets)"))
            return;

        // The game thread replaces presetNames when saving/deleting; hold the lock while we read it.
        std::lock_guard lock(state.mutex);

        float avail = ImGui::GetContentRegionAvail().x;

        const char* current = (state.selectedPreset >= 0 && state.selectedPreset < static_cast<int>(state.presetNames.size()))
            ? state.presetNames[state.selectedPreset].c_str()
            : (state.presetNames.empty() ? "<no presets saved yet>" : "<choose a preset>");

        ImGui::SetNextItemWidth(avail * 0.45f);
        if (ImGui::BeginCombo("##presetCombo", current))
        {
            for (int i = 0; i < static_cast<int>(state.presetNames.size()); ++i)
            {
                ImGui::PushID(i);
                if (ImGui::Selectable(state.presetNames[i].c_str(), state.selectedPreset == i))
                {
                    state.selectedPreset = i;
                    std::snprintf(state.presetNameBuf, sizeof(state.presetNameBuf), "%s", state.presetNames[i].c_str());
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }

        const bool hasSelection = state.selectedPreset >= 0 && state.selectedPreset < static_cast<int>(state.presetNames.size());
        ImGui::SameLine();
        ImGui::BeginDisabled(!hasSelection);
        if (ImGui::Button("Load"))
        {
            state.pendingPresetName = state.presetNames[state.selectedPreset];
            state.pendingPresetOp   = ForgeState::PresetOp::Load;
            DispatchBridgeTask();
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete"))
        {
            state.pendingPresetName = state.presetNames[state.selectedPreset];
            state.pendingPresetOp   = ForgeState::PresetOp::Delete;
            DispatchBridgeTask();
        }
        ImGui::EndDisabled();

        ImGui::SetNextItemWidth(avail * 0.45f);
        ImGui::InputTextWithHint("##presetName", "Preset name (e.g. Mage Robes, Archer Kit)...",
                                 state.presetNameBuf, sizeof(state.presetNameBuf));
        ImGui::SameLine();
        ImGui::BeginDisabled(state.presetNameBuf[0] == '\0' || state.ActiveSlotCount() == 0);
        if (ImGui::Button("Save current slots"))
        {
            state.pendingPresetName = state.presetNameBuf;
            state.pendingPresetOp   = ForgeState::PresetOp::Save;
            DispatchBridgeTask();
        }
        ImGui::EndDisabled();
        ImGui::TextColored(Color::kSubText, "Saving with an existing name overwrites it. File: Data/SKSE/Plugins/EnchantmentForge_Presets.ini");
        ImGui::Spacing();
    }

    static void DrawPreview(ForgeState& state)
    {
        ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
        if (!ImGui::CollapsingHeader("Preview"))
            return;

        const bool inPlace = state.replaceEquipped && state.targetFromEquipped;

        ImGui::Indent(S(8.f));
        ImGui::PushTextWrapPos(0.0f);

        // Item line
        std::string shownName;
        if (state.customItemName[0] != '\0')
            shownName = state.customItemName;
        else if (inPlace)
            shownName = "(keeps its current name)";
        else if (state.rollRandomOnForge && state.randomCategoryMode != ItemCategory::All)
            shownName = "<random item> [Forged]";
        else if (state.targetBaseFormID != 0)
        {
            shownName = state.targetBaseName;
            auto paren = shownName.rfind(" (");
            if (paren != std::string::npos) shownName.erase(paren);
            shownName += " [Forged]";
        }
        else
            shownName = "<no item selected>";

        ImGui::TextColored(Color::kAccent, "%s", shownName.c_str());
        ImGui::SameLine();
        ImGui::TextColored(Color::kSubText, inPlace ? "  - replaces the enchantment on your equipped item" : "  - new item added to your inventory");

        // Effects
        int shown = 0;
        for (const auto& s : state.slots)
        {
            if (!s.active || (s.effectFormID == 0 && s.label.empty())) continue;
            ++shown;
            std::string d = FormatEffectDescription(s.rawDesc, s.magnitude, s.duration);
            if (d.empty()) d = s.label;
            ImGui::Bullet();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(Color::kText, "%s", d.c_str());
            ImGui::PopTextWrapPos();
        }
        if (shown == 0)
            ImGui::TextColored(Color::kSubText, "No enchantments yet.");

        // Warnings
        if (state.HasDuplicateEffects())
            ImGui::TextColored(Color::kDanger, "! The same effect is in more than one slot. Duplicates usually don't stack, so combine them into one stronger slot.");
        if (state.targetHasBaseEnchantment && state.targetBaseFormID != 0)
            ImGui::TextColored(Color::kDanger, "! This item already has a built-in enchantment, which may stay active alongside the new one.");

        // Earned Mode cost
        if (state.config.earnedMode)
        {
            const ForgeCost cost = state.ComputeCost();
            const bool okGold = state.playerGold >= cost.gold;
            const bool okGems = state.playerFilledSoulGems >= cost.soulGems;
            ImGui::Text("Cost:");
            ImGui::SameLine();
            ImGui::TextColored(okGold ? Color::kSuccess : Color::kDanger, "%d gold (you have %d)", cost.gold, state.playerGold);
            ImGui::SameLine();
            ImGui::TextColored(okGems ? Color::kSuccess : Color::kDanger, " + %d filled soul gem(s) (you have %d)", cost.soulGems, state.playerFilledSoulGems);
            ImGui::TextColored(Color::kSubText, "Higher power, longer duration and higher charge cost more. Smallest souls are used first; Azura's Star and the Black Star are never consumed.");
        }
        if (state.config.balancedMode)
        {
            if (state.config.balancedSkillScaling)
                ImGui::TextColored(Color::kSubText, "Balanced Mode: power is capped at %.2fx each effect's normal strength (grows with your Enchanting skill, now %.0f).",
                                   state.BalancedMultiplierNow(), state.playerEnchantSkill);
            else
                ImGui::TextColored(Color::kSubText, "Balanced Mode: power is capped at %.1fx each effect's normal strength.", state.config.balancedMultiplier);
        }
        if (state.config.earnedMode && state.config.costSkillScaling)
            ImGui::TextColored(Color::kSubText, "Earned Mode cost x%.2f from your Enchanting skill (%.0f): higher skill, lower cost.", state.CostSkillFactor(), state.playerEnchantSkill);
        if (state.config.grantEnchantingXP)
            ImGui::TextColored(Color::kSubText, "Grants %.0f Enchanting XP per enchantment.", state.config.xpPerEnchantment);

        ImGui::PopTextWrapPos();
        ImGui::Unindent(S(8.f));
        ImGui::Spacing();
    }

    void __stdcall Render()
    {
        auto& state = ForgeState::Get();

#ifndef SMF_COMPAT_PAGE  // the SKSE Menu Framework page draws whenever the framework shows it
        if (!state.menuOpen.load(std::memory_order_relaxed))
            return;
#endif

        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const ImVec2 winSize{ (std::min)(S(780.f), display.x * 0.95f), (std::min)(S(900.f), display.y * 0.92f) };
        ImGui::SetNextWindowSize(winSize, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos({ (display.x - winSize.x) * 0.5f, (display.y - winSize.y) * 0.5f }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowBgAlpha(0.94f);

        ImGui::PushStyleColor(ImGuiCol_TitleBg,         { 0.12f, 0.10f, 0.08f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive,   Color::kHeader);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,         { 0.14f, 0.12f, 0.10f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,  { 0.22f, 0.18f, 0.14f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_SliderGrab,      Color::kAccent);
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive,Color::kAccent);
        ImGui::PushStyleColor(ImGuiCol_Button,          Color::kHeader);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,   Color::kHeaderHover);
        ImGui::PushStyleColor(ImGuiCol_CheckMark,       Color::kAccent);
        ImGui::PushStyleColor(ImGuiCol_Header,          { 0.85f, 0.55f, 0.10f, 0.35f });
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered,   { 0.85f, 0.55f, 0.10f, 0.55f });
        ImGui::PushStyleColor(ImGuiCol_Separator,       Color::kHeader);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,  4.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,    { 8.f, 5.f });

        bool windowOpen = true;
        char windowTitle[128];
        std::snprintf(windowTitle, sizeof(windowTitle),
                      "  Enchantment Forge  [Press %s or ESC to Close]###EnchantmentForgeWindow",
                      state.toggleKeyName.c_str());
        if (ImGui::Begin(windowTitle, &windowOpen, ImGuiWindowFlags_NoCollapse))
        {
            if (state.config.balancedMode || state.config.earnedMode)
            {
                std::string modes;
                if (state.config.balancedMode) modes += "Balanced Mode";
                if (state.config.earnedMode)   modes += modes.empty() ? "Earned Mode (costs gold + soul gems)" : "  |  Earned Mode (costs gold + soul gems)";
                ImGui::TextColored(Color::kSubText, "%s", modes.c_str());
            }

            // === 1. BASE ITEM SELECTOR ===
            DrawBaseItemSelector(state);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // === 2. ENCHANTMENT SLOTS ===
            int activeCount = state.ActiveSlotCount();
            ImGui::TextColored(Color::kHeader, "2. Enchantment Slots  (%d / 5 Active)", activeCount);
            ImGui::SameLine(ImGui::GetWindowWidth() - S(110.f));
            if (ImGui::SmallButton("Clear All"))
            {
                state.ResetAll();
            }

            for (int i = 0; i < 5; ++i)
                DrawSlotCard(i, state);

            ImGui::Spacing();

            // === PRESETS ===
            DrawPresetsRow(state);

            // Custom Name + Charge on one compact row
            float avail = ImGui::GetContentRegionAvail().x;
            ImGui::SetNextItemWidth(avail * 0.42f);
            ImGui::InputTextWithHint("##customName",
                                     state.replaceEquipped && state.targetFromEquipped ? "New name (optional, empty keeps current name)..." : "Custom Item Name (optional)...",
                                     state.customItemName, sizeof(state.customItemName));
            if (!state.targetHasType || state.targetIsWeapon)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(avail * 0.32f);
                ImGui::SliderFloat("Charge", &state.maxCharge, 500.f, 20000.f, "%.0f");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("How many hits the weapon lasts before it needs recharging. Higher = more hits (Ctrl+click to type a value).");
            }

            // === PREVIEW ===
            DrawPreview(state);

            // === FORGE BUTTON ===
            bool hasTarget = (state.targetBaseFormID != 0) ||
                             (state.rollRandomOnForge && state.randomCategoryMode != ItemCategory::All);
            const ForgeCost cost = state.ComputeCost();
            bool canAfford = !state.config.earnedMode ||
                             (state.playerGold >= cost.gold && state.playerFilledSoulGems >= cost.soulGems);
            bool canForge  = hasTarget && (activeCount > 0) && canAfford;

            if (!canForge)
            {
                ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.45f);
            }

            const bool inPlace = state.replaceEquipped && state.targetFromEquipped;
            ImGui::PushStyleColor(ImGuiCol_Button,        Color::kForgeBtn);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Color::kForgeBtnH);
            if (ImGui::Button(inPlace ? "  >>>  RE-ENCHANT EQUIPPED ITEM  <<<  " : "  >>>  FORGE ENCHANTED ITEM INTO INVENTORY  <<<  ",
                              { -1.f, S(36.f) }))
            {
                state.pendingForge = true;
                DispatchBridgeTask();
            }
            ImGui::PopStyleColor(2);

            if (!canForge)
            {
                ImGui::PopItemFlag();
                ImGui::PopStyleVar();
                if (!hasTarget)
                    ImGui::TextColored(Color::kDanger, "  * Step 1: Click a Random Category, Search a Specific Item, or Capture Equipped Gear above.");
                else if (activeCount == 0)
                    ImGui::TextColored(Color::kDanger, "  * Step 3: Click at least 1 compatible enchantment below to add it to a slot.");
                else
                    ImGui::TextColored(Color::kDanger, "  * Earned Mode: you need more gold or filled soul gems (see Preview).");
            }

            if (!state.lastResultMessage.empty())
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(state.lastResultIsError ? Color::kDanger : Color::kSuccess, "  %s", state.lastResultMessage.c_str());
                ImGui::PopTextWrapPos();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // === 3. SEARCHABLE ENCHANTMENT PICKER ===
            DrawEffectPicker(state);
        }
        ImGui::End();

        if (!windowOpen)
            state.menuOpen.store(false, std::memory_order_relaxed);

        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(12);
    }

    void Register()
    {
    }

} // namespace EF::UI
