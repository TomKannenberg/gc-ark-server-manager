// Lightweight ImGui UX mock for ARK Server Manager TODOs.
// Focus: layout and interactions; data loading/writing to be wired up later.

#include <imgui.h>
#include <string>
#include <vector>
#include <functional>

struct ItemRow {
    std::string name;
    std::string descPath;   // e.g., data/desc/serversettings/ActiveMods.md
    int progress = 0;       // 0-100
};

struct Section {
    std::string name;       // e.g., "Server Settings"
    std::string todoPath;   // e.g., todo/gameusersettings/serversettings.md
    std::vector<ItemRow> items;
};

struct UiState {
    std::vector<Section> sections;
    int selectedSection = 0;
    int selectedItem = -1;
    char search[128] = "";
};

static float SectionCompletion(const Section& s) {
    if (s.items.empty()) return 0.0f;
    float sum = 0.0f;
    for (auto& it : s.items) sum += it.progress;
    return sum / (100.0f * s.items.size());
}

static void TopBar(const UiState& state) {
    float total = 0.0f;
    int count = 0;
    for (auto& s : state.sections) {
        total += SectionCompletion(s);
        count++;
    }
    float overall = count ? total / count : 0.0f;
    if (ImGui::BeginMainMenuBar()) {
        ImGui::Text("ARK Server Manager");
        ImGui::Separator();
        ImGui::Text("Overall: %.0f%%", overall * 100.0f);
        ImGui::Separator();
        ImGui::TextDisabled("Data auto-load/save not wired (TODO)");
        ImGui::EndMainMenuBar();
    }
}

static void Sidebar(UiState& state) {
    ImGui::BeginChild("Sections", ImVec2(240, 0), true);
    for (int i = 0; i < (int)state.sections.size(); ++i) {
        const Section& s = state.sections[i];
        float pct = SectionCompletion(s);
        bool selected = state.selectedSection == i;
        if (ImGui::Selectable((s.name + "###sec" + std::to_string(i)).c_str(), selected)) {
            state.selectedSection = i;
            state.selectedItem = -1;
        }
        ImGui::SameLine();
        ImGui::ProgressBar(pct, ImVec2(80, 0));
    }
    ImGui::EndChild();
}

static bool MatchesFilter(const ItemRow& item, const char* filter) {
    if (!filter || !filter[0]) return true;
    std::string f = filter;
    std::string n = item.name;
    for (auto& c : f) c = (char)tolower(c);
    for (auto& c : n) c = (char)tolower(c);
    return n.find(f) != std::string::npos;
}

static void ItemsTable(UiState& state) {
    Section& sec = state.sections[state.selectedSection];
    ImGui::BeginChild("Items", ImVec2(0, 280), true);
    ImGui::InputTextWithHint("##search", "Filter items...", state.search, sizeof(state.search));
    ImGui::Separator();
    if (ImGui::BeginTable("itemsTable", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable)) {
        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, 50);
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Desc path");
        ImGui::TableHeadersRow();
        for (int i = 0; i < (int)sec.items.size(); ++i) {
            if (!MatchesFilter(sec.items[i], state.search)) continue;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            int pct = sec.items[i].progress;
            if (ImGui::SliderInt((std::string("##pct") + std::to_string(i)).c_str(), &pct, 0, 100, "%d%%")) {
                sec.items[i].progress = pct;
            }
            ImGui::TableSetColumnIndex(1);
            bool selected = state.selectedItem == i;
            if (ImGui::Selectable(sec.items[i].name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                state.selectedItem = i;
            }
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(sec.items[i].descPath.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

static void DetailPane(UiState& state) {
    Section& sec = state.sections[state.selectedSection];
    ImGui::BeginChild("Detail", ImVec2(0, 0), true);
    if (state.selectedItem >= 0 && state.selectedItem < (int)sec.items.size()) {
        ItemRow& item = sec.items[state.selectedItem];
        ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "%s", item.name.c_str());
        ImGui::Separator();
        ImGui::Text("Desc file: %s", item.descPath.c_str());
        ImGui::TextDisabled("TODO: load and render markdown/plaintext from descPath.");
        ImGui::Spacing();
        ImGui::Text("Progress");
        ImGui::SameLine();
        ImGui::SliderInt("##detailPct", &item.progress, 0, 100, "%d%%");
        ImGui::Spacing();
        ImGui::TextDisabled("Future: open file, edit notes, link to data/refs/*.tsv");
    } else {
        ImGui::TextDisabled("Select an item to view details.");
    }
    ImGui::EndChild();
}

void RenderUiMock(UiState& state) {
    TopBar(state);
    ImGui::SetNextWindowPos(ImVec2(0, 20), ImGuiCond_Once);
    ImGui::SetNextWindowSize(ImVec2(1280, 700), ImGuiCond_Once);
    ImGui::Begin("ARK Server Manager - TODO UX", nullptr, ImGuiWindowFlags_NoCollapse);
    ImGui::Columns(2, nullptr, false);
    Sidebar(state);
    ImGui::NextColumn();
    ItemsTable(state);
    DetailPane(state);
    ImGui::End();
}

// Sample data for designers; replace with loaders that parse todo/*.md and desc files.
static UiState DemoState() {
    UiState s;
    s.sections = {
        {
            "Server Settings",
            "todo/gameusersettings/serversettings.md",
            {
                {"ActiveMods", "data/desc/serversettings/ActiveMods.md", 0},
                {"AdminLogging", "data/desc/serversettings/AdminLogging.md", 0},
                {"AllowCaveBuildingPvE", "data/desc/serversettings/AllowCaveBuildingPvE.md", 0},
            }
        },
        {
            "Game.ini",
            "todo/gameini/game.ini.md",
            {
                {"DinoClassDamageMultipliers", "data/desc/game.ini/DinoClassDamageMultipliers.md", 0},
                {"TamedDinoClassDamageMultipliers", "data/desc/game.ini/TamedDinoClassDamageMultipliers.md", 0},
            }
        },
        {
            "DynamicConfig",
            "todo/dynamicconfig.md",
            {
                {"ActiveEventColors", "data/desc/dynamicconfig/ActiveEventColors.md", 0},
            }
        }
    };
    return s;
}

// Provide an entry for easy integration into your existing main loop.
// Call SetupDemoState() once, then RenderUiMock(state) each frame.
UiState SetupDemoState() { return DemoState(); }
