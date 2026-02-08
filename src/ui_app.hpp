#pragma once

#include <imgui.h>
#include <string>
#include <unordered_map>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <cstdint>
#define NOMINMAX
#include <windows.h>
#include <terminal.h>

enum class ConfigFile {
    All = 0,
    Params,
    GameUserSettings,
    GameIni
};

enum class ParamType {
    Bool = 0,
    Int,
    Float,
    String,
    Enum,
    StringList
};

enum class GameFlavor {
    Evolved = 0,
    Ascended
};

enum class ParamSort {
    NameAsc = 0,
    NameDesc,
    Category,
    File,
    Enabled,
    Key
};

struct FilesViewState {
    bool includeParams = true;
    bool includeGus = true;
    bool includeGameIni = true;
    std::string paramsText;
    std::string gusText;
    std::string gusClientText;
    std::vector<std::string> gusSupplyCrateOverrides;
    std::string gameIniText;
    std::vector<std::string> paramsInvalid;
    std::vector<std::string> gusInvalid;
    std::vector<std::string> gameIniInvalid;
    int paramsKnown = 0;
    int paramsUnknown = 0;
    int gusKnown = 0;
    int gusUnknown = 0;
    int gameIniKnown = 0;
    int gameIniUnknown = 0;
};

struct KeyValueRow {
    std::string key;
    float value = 1.0f;
};

struct ParamValue {
    bool enabled = false; // If false, use defaults/omit from output.
    bool b = false;
    int i = 0;
    float f = 0.0f;
    std::string s;
    int enumIndex = 0;
    std::vector<std::string> list;
    std::vector<KeyValueRow> kv;
    std::string notes;
    bool reveal = false; // For password fields.
};

struct SshConfig {
    std::string host;
    std::string port = "22";
    std::string user;
    bool useKey = true;
    std::string keyPath;
    bool autoSendPassword = true;
    bool autoConnectOnStart = false;
    bool usePty = true;
    int connectTimeout = 10;
    bool verbose = false;
    bool passwordOnly = false;
};

struct CustomDef {
    int id = 0;
    std::string name;
    std::string key;
    ConfigFile file = ConfigFile::Params;
    ParamType type = ParamType::String;
    std::string category;
    std::string description;
    std::vector<std::string> enumOptions;
    ParamValue defaults;
};

struct ParamDef {
    int id = 0;
    std::string rawName;
    std::string name;
    std::string key;
    ConfigFile file = ConfigFile::Params;
    ParamType type = ParamType::String;
    std::string category;
    std::string descPath;
    std::string todoPath;
    int progress = 0;
    bool inASA = true;
    bool inASE = true;
    std::string units;
    std::string placeholder;
    std::vector<std::string> enumOptions;
    bool hasRange = false;
    float minValue = 0.0f;
    float maxValue = 0.0f;
    float step = 1.0f;
    bool advanced = false;
    bool isPassword = false;
    bool cliFlag = false;
    ParamValue defaults;
};

struct ServerProfile {
    std::string name;
    std::vector<ParamValue> values;
    int selectedParam = -1;
    int selectedCustom = -1;
    GameFlavor flavor = GameFlavor::Evolved;
    bool usePreaquatica = true;
    std::string installDir;
    bool installViaSsh = false;
    SshConfig ssh;
    FilesViewState files;
    std::vector<ParamValue> customValues;
};

class UiApp {
public:
    UiApp();

    void render();

    const std::vector<ServerProfile>& getServers() const { return servers_; }
    std::vector<ServerProfile>&       getServers()       { return servers_; }
    const std::vector<ParamDef>&      getParamDefs() const { return defs_; }
    float titleBarHeight() const { return titleBarHeight_; }
    bool titleBarHovered() const { return titleBarHovered_; }
    void setWindowHandle(void* hwnd) { windowHandle_ = hwnd; }

private:
    static constexpr int kAllViewId = -2;
    static constexpr int kFilesViewId = -3;
    static constexpr int kCustomViewId = -4;
    static constexpr int kSshViewId = -5;
    static constexpr int kDashboardViewId = -6;
    struct FolderPickerState {
        bool open = false;
        int targetServer = -1;
        std::string basePath;
        std::string currentPath;
        std::string selectedName;
        std::string error;
        bool remote = false;
        bool remoteDirty = false;
        std::vector<std::string> remoteDirs;
        bool pendingInstall = false;
        int pendingAppId = 0;
        char newName[64] = "";
    };

    struct DashboardState {
        std::atomic<bool> running{false};
        std::atomic<bool> stop{false};
        int serverIndex = -1;
        std::thread thread;
        std::mutex mutex;
        std::string status;
        bool connected = false;
        unsigned long long lastSampleTick = 0;
        unsigned long long lastCpuTotal = 0;
        unsigned long long lastCpuIdle = 0;
        unsigned long long lastDiskReadSectors = 0;
        unsigned long long lastDiskWriteSectors = 0;
        bool haveCpu = false;
        bool haveDisk = false;
        bool manualStop = false;
        std::string mountPath;
        std::string diskDevice;
        std::vector<float> cpuHistory;
        std::vector<float> ramHistory;
        std::vector<float> diskUsageHistory;
        std::vector<float> diskReadHistory;
        std::vector<float> diskWriteHistory;
        std::vector<float> freeGbHistory;
        float lastCpu = 0.0f;
        float lastRam = 0.0f;
        float lastDiskUsage = 0.0f;
        float lastDiskRead = 0.0f;
        float lastDiskWrite = 0.0f;
        float lastFreeGb = 0.0f;
    };

    struct FileSyncState {
        std::atomic<bool> running{false};
        std::atomic<bool> stop{false};
        int serverIndex = -1;
        std::thread thread;
        std::mutex mutex;
        uint64_t generation = 0;
        bool pendingPull = false;
        unsigned long long lastPullTick = 0;
        std::string installDir;
        SshConfig ssh;
        bool includeParams = true;
        bool includeGus = true;
        bool includeGameIni = true;
        bool allowParams = true;
        bool allowGus = true;
        bool allowGameIni = true;
        std::string paramsText;
        std::string gusText;
        std::string gameIniText;
        std::string lastPushedParams;
        std::string lastPushedGus;
        std::string lastPushedGameIni;
        std::string status;
        bool ok = true;
        unsigned long long statusTick = 0;
    };

    std::vector<ParamDef> defs_;
    std::vector<CustomDef> customDefs_;
    std::vector<ServerProfile> servers_;
    int activeServer_ = 0;
    int pendingClose_ = -1;
    int nextServerId_ = 1;
    int nextCustomId_ = 1;
    std::string appDataDir_;
    struct SshSession {
        bool active = false;
        bool connecting = false;
        int serverIndex = -1;
        std::string output;
        std::string display;
        bool autoScroll = true;
        char input[512] = "";
        uintptr_t socket = static_cast<uintptr_t>(-1);
        void* session = nullptr;
        void* channel = nullptr;
        std::thread ioThread;
        std::atomic<bool> stop{false};
        std::mutex outputMutex;
        std::mutex inputMutex;
        std::string inputQueue;
        bool hasNewOutput = false;
        bool displayDirty = false;
        bool editingOutput = false;
        std::string passwordToSend;
        int autoPasswordAttempts = 0;
        bool usedPty = false;
        bool receivedData = false;
        bool hintShown = false;
        unsigned long long startTick = 0;
        bool awaitingPassword = false;
        bool terminalFocused = false;
        std::string captureText;
        std::mutex sessionMutex;
    };
    SshSession sshSession_;
    Terminal sshTerminal_;
    DashboardState dashboard_;
    FileSyncState fileSync_;

    ConfigFile fileFilter_ = ConfigFile::All;
    std::string categoryFilter_;
    int gusSectionFilter_ = 0;
    bool showOnlyEnabled_ = false;
    bool showAdvanced_ = false;
    bool showASA_ = true;
    bool showASE_ = true;
    char search_[128] = "";
    ParamSort sortOrder_ = ParamSort::NameAsc;

    std::unordered_map<std::string, std::string> docCache_;
    std::unordered_map<int, std::string> listScratch_;
    std::string lastProfilesSnapshot_;
    unsigned long long lastProfilesCheckTick_ = 0;
    std::string filesSyncStatus_;
    unsigned long long filesSyncStatusTick_ = 0;
    bool filesSyncOk_ = true;

    ConfigFile allViewFileFilter_ = ConfigFile::All;
    std::string allViewCategoryFilter_;
    int allViewGusSectionFilter_ = 0;
    bool allViewOnlyEnabled_ = false;
    bool allViewShowAdvanced_ = false;
    bool allViewShowASA_ = true;
    bool allViewShowASE_ = true;
    char allViewSearch_[128] = "";
    ParamSort allViewSortOrder_ = ParamSort::NameAsc;
    float titleBarHeight_ = 0.0f;
    bool titleBarHovered_ = false;
    void* windowHandle_ = nullptr;
    FolderPickerState folderPicker_;

    void drawTopBar();
    void drawServerTabs();
    void drawServerWorkspace(ServerProfile& server);
    void drawNavPanel(ServerProfile& server, const std::vector<int>& filtered);
    void drawDetailPanel(ServerProfile& server);
    void drawParamEditor(const ParamDef& def, ParamValue& value);
    void drawAllView(ServerProfile& server);
    void drawInlineControl(const ParamDef& def, ParamValue& value);
    void drawFilesView(ServerProfile& server);
    void drawCustomDetail(ServerProfile& server);
    void drawSshView(ServerProfile& server);
    void drawDashboardView(ServerProfile& server);
    void parseIntoSettings(ServerProfile& server,
                           const std::string& text,
                           ConfigFile file,
                           int& known,
                           int& unknown,
                           std::vector<std::string>& invalidLines);
    void ensureCustomValues(ServerProfile& server);
    void loadProfiles();
    void saveProfilesIfNeeded();
    std::string profilesPath() const;
    void saveCustomSettings();
    void loadCustomSettings();
    std::string customSettingsPath() const;
    bool startSshSession(int serverIndex, const SshConfig& cfg);
    void stopSshSession();
    void sendSshRaw(const std::string& bytes);
    void sendSshLine(const std::string& line);
    void startDashboardSession(ServerProfile& server);
    void stopDashboardSession(bool manual = false);
    void startFileSyncSession(ServerProfile& server);
    void stopFileSyncSession();
    void queueFileSync(ServerProfile& server,
                       const std::string& desiredParams,
                       const std::string& desiredGus,
                       const std::string& desiredGameIni);
    void openFolderPicker(int serverIndex, bool pendingInstall, int pendingAppId);
    void drawFolderPickerPopup();
    bool syncFilesFromServer(ServerProfile& server,
                             std::string* errorOut = nullptr,
                             int* backupCountOut = nullptr,
                             const std::string* desiredParams = nullptr,
                             const std::string* desiredGus = nullptr,
                             const std::string* desiredGameIni = nullptr,
                             bool protectOverrides = false,
                             bool* reappliedOut = nullptr);
    bool syncFilesToServer(ServerProfile& server, std::string* errorOut = nullptr);

    std::vector<int> buildFilteredList(const ServerProfile& server) const;
    std::vector<int> buildFilteredList(const ServerProfile& server,
                                       ConfigFile fileFilter,
                                       const std::string& categoryFilter,
                                       int gusSectionFilter,
                                       bool onlyEnabled,
                                       bool showAdvanced,
                                       const char* search) const;
    bool passesPlatformFilter(const ParamDef& def, bool showASA, bool showASE) const;
    std::vector<std::string> buildCategories(ConfigFile fileFilter) const;
    const std::string& loadDocText(const std::string& path);
    void saveTodoProgress(const ParamDef& def);
    float overallTodoCompletion() const;
    float categoryCompletion(const std::string& category) const;

    void applyToAllServers(int paramId, const ParamValue& value);
    void applyCustomToAllServers(int customIndex, const ParamValue& value);
    void resetToDefault(int paramId, ParamValue& value);
    void resetCustomToDefault(const CustomDef& def, ParamValue& value);

    ServerProfile makeDefaultServer(const std::string& name) const;
};

UiApp MakeDemoUiApp();



