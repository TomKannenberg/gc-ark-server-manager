#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <libssh2.h>

#include "ui_app.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <mutex>
#include <atomic>
#include <windows.h>
#include <shlobj.h>
#include <wincred.h>
#include <sstream>
#include <string_view>
#include <cstdio>

#pragma comment(lib, "Advapi32.lib")

static std::string BuildProfilesSnapshot(const std::vector<ServerProfile>& servers,
                                         const std::vector<ParamDef>& defs,
                                         const std::vector<CustomDef>& customDefs);

static bool DebugTerminalEnabled() {
    static int cached = -1;
    if (cached == -1) {
        const char* env = std::getenv("ARKSM_DEBUG_TERMINAL");
        cached = (env && *env && std::strcmp(env, "0") != 0) ? 1 : 0;
    }
    return cached == 1;
}

static FILE* DebugTerminalFile() {
    static bool tried = false;
    static FILE* fp = nullptr;
    if (tried) return fp;
    tried = true;
    const char* path = std::getenv("ARKSM_DEBUG_LOG");
    if (!path || !*path) return fp;
#if defined(_WIN32)
    fopen_s(&fp, path, "a");
#else
    fp = std::fopen(path, "a");
#endif
    return fp;
}

static void DebugLogBytes(const char* tag, const char* data, size_t len) {
    if (!DebugTerminalEnabled() || !data || len == 0) return;
    FILE* out = DebugTerminalFile();
    if (!out) return;
    const size_t maxLen = 512;
    size_t n = len > maxLen ? maxLen : len;
    std::fprintf(out, "[ssh][%s] %zu bytes: ", tag, len);
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = static_cast<unsigned char>(data[i]);
        if (c >= 32 && c < 127) {
            std::fputc(c, out);
        } else if (c == '\r') {
            std::fputs("\\r", out);
        } else if (c == '\n') {
            std::fputs("\\n", out);
        } else if (c == '\t') {
            std::fputs("\\t", out);
        } else {
            std::fprintf(out, "\\x%02X", c);
        }
    }
    if (len > maxLen) std::fputs(" ...", out);
    std::fputc('\n', out);
    std::fflush(out);
}

static std::string Trim(const std::string& text) {
    size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, end - start + 1);
}

static bool StartsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

static int InputTextCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* str = static_cast<std::string*>(data->UserData);
        str->resize(data->BufTextLen);
        data->Buf = str->data();
    }
    return 0;
}

static bool InputTextString(const char* label, std::string* str, ImGuiInputTextFlags flags = 0) {
    if (str->capacity() < 64) str->reserve(64);
    flags |= ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputText(label, str->data(), str->capacity() + 1, flags, InputTextCallback, str);
}

static bool InputTextWithHintString(const char* label, const char* hint, std::string* str, ImGuiInputTextFlags flags = 0) {
    if (str->capacity() < 64) str->reserve(64);
    flags |= ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputTextWithHint(label, hint, str->data(), str->capacity() + 1, flags, InputTextCallback, str);
}

static bool InputTextMultilineString(const char* label, std::string* str, ImVec2 size, ImGuiInputTextFlags flags = 0) {
    if (str->capacity() < 256) str->reserve(256);
    flags |= ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputTextMultiline(label, str->data(), str->capacity() + 1, size, flags, InputTextCallback, str);
}

static std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static bool ContainsCaseInsensitive(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

static const char* FileLabel(ConfigFile file) {
    switch (file) {
        case ConfigFile::Params: return "params.txt";
        case ConfigFile::GameUserSettings: return "GameUserSettings.ini";
        case ConfigFile::GameIni: return "Game.ini";
        default: return "All";
    }
}

static const char* TypeLabel(ParamType type) {
    switch (type) {
        case ParamType::Bool: return "Bool";
        case ParamType::Int: return "Int";
        case ParamType::Float: return "Float";
        case ParamType::String: return "Text";
        case ParamType::Enum: return "Enum";
        case ParamType::StringList: return "List";
        default: return "Value";
    }
}

static int ClampInt(int value, int minValue, int maxValue) {
    if (value < minValue) return minValue;
    if (value > maxValue) return maxValue;
    return value;
}

static float ClampFloat(float value, float minValue, float maxValue) {
    if (value < minValue) return minValue;
    if (value > maxValue) return maxValue;
    return value;
}

static std::string JoinList(const std::vector<std::string>& list, const char* sep) {
    std::ostringstream oss;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) oss << sep;
        oss << list[i];
    }
    return oss.str();
}

static std::vector<std::string> SplitCsv(const std::string& text) {
    std::vector<std::string> out;
    std::string token;
    std::stringstream ss(text);
    while (std::getline(ss, token, ',')) {
        token.erase(0, token.find_first_not_of(" \t\r\n"));
        token.erase(token.find_last_not_of(" \t\r\n") + 1);
        if (!token.empty()) out.push_back(token);
    }
    return out;
}

static std::string GetAppDataDir() {
    char path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path))) {
        std::string dir = std::string(path) + "\\ARKServerManager";
        CreateDirectoryA(dir.c_str(), nullptr);
        return dir;
    }
    return ".";
}

static std::string EscapeText(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') {}
        else out += c;
    }
    return out;
}

static std::string UnescapeText(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\\' && i + 1 < text.size()) {
            char n = text[i + 1];
            if (n == 'n') {
                out += '\n';
                ++i;
            } else if (n == '\\') {
                out += '\\';
                ++i;
            } else {
                out += c;
            }
        } else {
            out += c;
        }
    }
    return out;
}

static std::string ToFileString(ConfigFile file) {
    switch (file) {
        case ConfigFile::Params: return "Params";
        case ConfigFile::GameUserSettings: return "GameUserSettings";
        case ConfigFile::GameIni: return "GameIni";
        default: return "All";
    }
}

static ConfigFile ParseFileString(const std::string& text) {
    std::string t = ToLower(text);
    if (t.find("gameuser") != std::string::npos || t == "gus") return ConfigFile::GameUserSettings;
    if (t.find("gameini") != std::string::npos) return ConfigFile::GameIni;
    if (t.find("param") != std::string::npos) return ConfigFile::Params;
    return ConfigFile::Params;
}

static std::string ToTypeString(ParamType type) {
    switch (type) {
        case ParamType::Bool: return "Bool";
        case ParamType::Int: return "Int";
        case ParamType::Float: return "Float";
        case ParamType::String: return "String";
        case ParamType::Enum: return "Enum";
        case ParamType::StringList: return "List";
        default: return "String";
    }
}

static ParamType ParseTypeString(const std::string& text) {
    std::string t = ToLower(text);
    if (t.find("bool") != std::string::npos) return ParamType::Bool;
    if (t.find("int") != std::string::npos) return ParamType::Int;
    if (t.find("float") != std::string::npos || t.find("double") != std::string::npos) return ParamType::Float;
    if (t.find("enum") != std::string::npos) return ParamType::Enum;
    if (t.find("list") != std::string::npos) return ParamType::StringList;
    return ParamType::String;
}

static bool ParseBool(const std::string& text) {
    std::string t = ToLower(Trim(text));
    return t == "1" || t == "true" || t == "yes" || t == "on";
}

static bool LaunchSteamCmdInstall(HWND owner, const std::string& installDir, int appId, bool usePreaquatica) {
    if (installDir.empty()) return false;
    std::ostringstream cmd;
    cmd << "steamcmd +force_install_dir \""
        << installDir
        << "\" +login anonymous +app_update "
        << appId;
    if (usePreaquatica) {
        cmd << " -beta preaquatica";
    }
    cmd << " validate +quit";
    std::string cmdLine = cmd.str();

    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessA(
        nullptr,
        cmdLine.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NEW_CONSOLE,
        nullptr,
        nullptr,
        &si,
        &pi
    );
    if (!ok) {
        MessageBoxA(owner,
                    "SteamCMD was not found. Install SteamCMD and make sure it is in your PATH.",
                    "SteamCMD not found",
                    MB_OK | MB_ICONWARNING);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

static std::string NormalizePath(const std::string& pathText) {
    std::error_code ec;
    std::filesystem::path p(pathText);
    if (p.empty()) return "";
    auto abs = std::filesystem::absolute(p, ec);
    if (ec) abs = p;
    auto canon = std::filesystem::weakly_canonical(abs, ec);
    if (ec) return abs.string();
    return canon.string();
}

static std::string MakeRelativeDisplayPath(const std::string& basePath, const std::string& currentPath) {
    std::error_code ec;
    std::filesystem::path base(basePath);
    std::filesystem::path current(currentPath);
    auto rel = std::filesystem::relative(current, base, ec);
    if (ec || rel.empty() || rel == ".") return "(base)";
    return rel.string();
}

static bool IsSamePath(const std::string& a, const std::string& b) {
    std::error_code ec;
    std::filesystem::path pa(a);
    std::filesystem::path pb(b);
    auto na = std::filesystem::weakly_canonical(pa, ec);
    if (ec) na = pa.lexically_normal();
    ec.clear();
    auto nb = std::filesystem::weakly_canonical(pb, ec);
    if (ec) nb = pb.lexically_normal();
    return na == nb;
}

struct TodoEntry {
    int progress = 0;
    std::string name;
    std::string descPath;
};

static bool ParseTodoLine(const std::string& line, TodoEntry& out) {
    if (!StartsWith(line, "- [ ] ")) return false;
    size_t pctPos = line.find('%');
    if (pctPos == std::string::npos) return false;
    size_t pctStart = 6;
    std::string pctText = Trim(line.substr(pctStart, pctPos - pctStart));
    if (pctText.empty()) return false;
    int pct = 0;
    try {
        pct = std::stoi(pctText);
    } catch (...) {
        return false;
    }
    size_t nameStart = pctPos + 2;
    size_t descStart = line.rfind(" (");
    size_t descEnd = line.rfind(')');
    if (descStart == std::string::npos || descEnd == std::string::npos || descEnd <= descStart + 2) return false;
    std::string name = Trim(line.substr(nameStart, descStart - nameStart));
    std::string descPath = Trim(line.substr(descStart + 2, descEnd - descStart - 2));
    if (name.empty() || descPath.empty()) return false;
    out.progress = pct;
    out.name = name;
    out.descPath = descPath;
    return true;
}

static std::string StripMarkup(std::string text) {
    while (true) {
        size_t pos = text.find("'''");
        if (pos == std::string::npos) break;
        text.erase(pos, 3);
    }
    while (true) {
        size_t lt = text.find('<');
        size_t gt = text.find('>', lt == std::string::npos ? 0 : lt);
        if (lt == std::string::npos || gt == std::string::npos || gt <= lt) break;
        text.erase(lt, gt - lt + 1);
    }
    return Trim(text);
}

static std::string InferCategory(ConfigFile file, const std::string& key, const std::string& rawName, const std::string& todoPath) {
    std::string hay = ToLower(key + " " + rawName);
    if (file == ConfigFile::Params) {
        if (hay.find("port") != std::string::npos || hay.find("ip") != std::string::npos || hay.find("cluster") != std::string::npos || hay.find("multihome") != std::string::npos) return "Network & Ports";
        if (hay.find("mod") != std::string::npos || hay.find("map") != std::string::npos) return "Mods & Maps";
        if (hay.find("log") != std::string::npos || hay.find("log") != std::string::npos) return "Logging & Diagnostics";
        if (hay.find("event") != std::string::npos || hay.find("culture") != std::string::npos) return "Events & Locale";
        if (hay.find("battleye") != std::string::npos || hay.find("secure") != std::string::npos || hay.find("cheat") != std::string::npos) return "Security";
        if (hay.find("thread") != std::string::npos || hay.find("perf") != std::string::npos || hay.find("memory") != std::string::npos) return "Performance";
        return "General";
    }
    if (file == ConfigFile::GameUserSettings) {
        if (todoPath.find("sessionsettings") != std::string::npos) return "Session & Ports";
        if (hay.find("password") != std::string::npos || hay.find("admin") != std::string::npos || hay.find("rcon") != std::string::npos) return "Access & Admin";
        if (hay.find("xp") != std::string::npos || hay.find("taming") != std::string::npos || hay.find("harvest") != std::string::npos || hay.find("multiplier") != std::string::npos) return "Gameplay - Rates";
        if (hay.find("damage") != std::string::npos || hay.find("resistance") != std::string::npos) return "Gameplay - Combat";
        if (hay.find("day") != std::string::npos || hay.find("night") != std::string::npos || hay.find("time") != std::string::npos) return "Time of Day";
        if (hay.find("difficulty") != std::string::npos) return "Difficulty";
        if (hay.find("tribe") != std::string::npos) return "Tribes";
        if (hay.find("structure") != std::string::npos) return "Structures";
        if (hay.find("dino") != std::string::npos) return "Creatures";
        if (hay.find("pve") != std::string::npos || hay.find("pvp") != std::string::npos) return "PvP / PvE";
        return "General";
    }
    if (file == ConfigFile::GameIni) {
        if (hay.find("baby") != std::string::npos || hay.find("mating") != std::string::npos || hay.find("egg") != std::string::npos || hay.find("imprint") != std::string::npos) return "Breeding & Imprint";
        if (hay.find("xp") != std::string::npos || hay.find("experience") != std::string::npos) return "XP & Progression";
        if (hay.find("engram") != std::string::npos) return "Engrams";
        if (hay.find("structure") != std::string::npos) return "Structures";
        if (hay.find("dino") != std::string::npos || hay.find("npc") != std::string::npos) return "Creatures";
        return "Gameplay Rules";
    }
    return "General";
}

static void ApplyHeuristics(ParamDef& def) {
    std::string keyLower = ToLower(def.key);
    if (def.type == ParamType::Int && keyLower.find("port") != std::string::npos) {
        def.hasRange = true;
        def.minValue = 1.0f;
        def.maxValue = 65535.0f;
        def.step = 1.0f;
    }
    if (def.type == ParamType::Float && keyLower.find("multiplier") != std::string::npos && !def.hasRange) {
        def.hasRange = true;
        def.minValue = 0.1f;
        def.maxValue = 10.0f;
        def.step = 0.1f;
    }
}

static void ApplyDescMetadata(ParamDef& def) {
    std::ifstream in(def.descPath);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (StartsWith(trimmed, "name =")) {
            def.key = Trim(trimmed.substr(6));
        } else if (StartsWith(trimmed, "type =")) {
            std::string typeText = ToLower(Trim(trimmed.substr(6)));
            if (typeText.find("bool") != std::string::npos) def.type = ParamType::Bool;
            else if (typeText.find("int") != std::string::npos) def.type = ParamType::Int;
            else if (typeText.find("float") != std::string::npos || typeText.find("double") != std::string::npos) def.type = ParamType::Float;
            else if (typeText.find("list") != std::string::npos) def.type = ParamType::StringList;
            else if (typeText.find("enum") != std::string::npos) def.type = ParamType::Enum;
            else if (typeText.find("string") != std::string::npos && def.type == ParamType::String) def.type = ParamType::String;
        } else if (StartsWith(trimmed, "default =")) {
            std::string defText = Trim(trimmed.substr(9));
            if (def.type == ParamType::Bool) {
                def.defaults.b = (ToLower(defText) == "true");
            } else if (def.type == ParamType::Int) {
                try { def.defaults.i = std::stoi(defText); } catch (...) {}
            } else if (def.type == ParamType::Float) {
                try { def.defaults.f = std::stof(defText); } catch (...) {}
            } else if (def.type == ParamType::String) {
                def.defaults.s = defText;
            } else if (def.type == ParamType::StringList) {
                def.defaults.list = SplitCsv(defText);
            } else if (def.type == ParamType::Enum) {
                def.defaults.s = defText;
            }
        } else if (StartsWith(ToLower(trimmed), "inasa =")) {
            std::string value = ToLower(Trim(trimmed.substr(7)));
            if (value == "no") def.inASA = false;
        } else if (StartsWith(ToLower(trimmed), "inase =")) {
            std::string value = ToLower(Trim(trimmed.substr(7)));
            if (value == "no") def.inASE = false;
        }
    }
}

static std::string ValueToString(const ParamDef& def, const ParamValue& value) {
    std::ostringstream oss;
    switch (def.type) {
        case ParamType::Bool:
            oss << (value.b ? "True" : "False");
            break;
        case ParamType::Int:
            oss << value.i;
            break;
        case ParamType::Float:
            oss << value.f;
            break;
        case ParamType::String:
            oss << value.s;
            break;
        case ParamType::Enum:
            if (value.enumIndex >= 0 && value.enumIndex < (int)def.enumOptions.size()) {
                if (!value.s.empty()) oss << value.s;
                else oss << def.enumOptions[value.enumIndex];
            } else {
                oss << value.s;
            }
            break;
        case ParamType::StringList:
            oss << JoinList(value.list, ",");
            break;
        default:
            break;
    }
    return oss.str();
}

static std::string BuildPreviewLine(const ParamDef& def, const ParamValue& value) {
    ParamValue preview = value;
    if (!preview.enabled) preview = def.defaults;
    std::string val = ValueToString(def, preview);
    if (def.file == ConfigFile::Params) {
        if (def.cliFlag) {
            return preview.enabled ? def.key : "(not set)";
        }
        return def.key + "=" + val;
    }
    return def.key + "=" + val;
}

static std::string ValueToString(const CustomDef& def, const ParamValue& value) {
    std::ostringstream oss;
    switch (def.type) {
        case ParamType::Bool:
            oss << (value.b ? "True" : "False");
            break;
        case ParamType::Int:
            oss << value.i;
            break;
        case ParamType::Float:
            oss << value.f;
            break;
        case ParamType::String:
            oss << value.s;
            break;
        case ParamType::Enum:
            if (value.enumIndex >= 0 && value.enumIndex < (int)def.enumOptions.size()) {
                if (!value.s.empty()) oss << value.s;
                else oss << def.enumOptions[value.enumIndex];
            } else {
                oss << value.s;
            }
            break;
        case ParamType::StringList:
            oss << JoinList(value.list, ",");
            break;
        default:
            break;
    }
    return oss.str();
}

static std::string BuildPreviewLine(const CustomDef& def, const ParamValue& value) {
    ParamValue preview = value;
    if (!preview.enabled) preview = def.defaults;
    std::string val = ValueToString(def, preview);
    if (def.file == ConfigFile::Params) {
        return def.key + "=" + val;
    }
    return def.key + "=" + val;
}

static std::string TrimQuotes(std::string text) {
    text = Trim(text);
    if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') ||
                             (text.front() == '\'' && text.back() == '\''))) {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

static bool ParseValueInto(ParamType type, const std::vector<std::string>& enumOptions,
                           const std::string& raw, ParamValue& out) {
    std::string text = TrimQuotes(raw);
    try {
        switch (type) {
            case ParamType::Bool: {
                std::string t = ToLower(text);
                out.b = (t == "true" || t == "1" || t == "yes" || t == "on");
                return true;
            }
            case ParamType::Int:
                out.i = std::stoi(text);
                return true;
            case ParamType::Float:
                out.f = std::stof(text);
                return true;
            case ParamType::String:
                out.s = text;
                return true;
            case ParamType::Enum: {
                out.s = text;
                if (!enumOptions.empty()) {
                    for (size_t i = 0; i < enumOptions.size(); ++i) {
                        if (ToLower(enumOptions[i]) == ToLower(text)) {
                            out.enumIndex = (int)i;
                            break;
                        }
                    }
                }
                return true;
            }
            case ParamType::StringList:
                out.list = SplitCsv(text);
                return true;
            default:
                break;
        }
    } catch (...) {
        return false;
    }
    return false;
}

static std::unordered_map<std::string, std::string> ParseIniText(const std::string& text) {
    std::unordered_map<std::string, std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty()) continue;
        if (StartsWith(trimmed, ";") || StartsWith(trimmed, "#") || StartsWith(trimmed, "//")) continue;
        if (trimmed.front() == '[') continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Trim(trimmed.substr(0, eq));
        std::string value = Trim(trimmed.substr(eq + 1));
        size_t comment = value.find_first_of(";#");
        if (comment != std::string::npos) {
            value = Trim(value.substr(0, comment));
        }
        if (key.empty()) continue;
        out[ToLower(key)] = value;
    }
    return out;
}

static std::vector<std::string> ParseParamsTokens(const std::string& text) {
    std::vector<std::string> tokens;
    std::string token;
    bool inQuote = false;
    char quoteChar = '\0';
    for (char c : text) {
        if ((c == '"' || c == '\'') && (!inQuote || c == quoteChar)) {
            inQuote = !inQuote;
            quoteChar = c;
            token.push_back(c);
            continue;
        }
        if (!inQuote && std::isspace(static_cast<unsigned char>(c))) {
            if (!token.empty()) {
                tokens.push_back(token);
                token.clear();
            }
        } else {
            token.push_back(c);
        }
    }
    if (!token.empty()) tokens.push_back(token);
    return tokens;
}

static std::unordered_map<std::string, std::string> ParseIniTextWithErrors(
    const std::string& text,
    std::vector<std::string>& invalidLines) {
    invalidLines.clear();
    std::unordered_map<std::string, std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty()) continue;
        if (StartsWith(trimmed, ";") || StartsWith(trimmed, "#") || StartsWith(trimmed, "//")) continue;
        if (trimmed.front() == '[') continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            invalidLines.push_back(trimmed);
            continue;
        }
        std::string key = Trim(trimmed.substr(0, eq));
        std::string value = Trim(trimmed.substr(eq + 1));
        size_t comment = value.find_first_of(";#");
        if (comment != std::string::npos) {
            value = Trim(value.substr(0, comment));
        }
        if (key.empty()) {
            invalidLines.push_back(trimmed);
            continue;
        }
        out[ToLower(key)] = value;
    }
    return out;
}

static std::unordered_map<std::string, std::string> ParseParamsTextWithErrors(
    const std::string& text,
    std::vector<std::string>& invalidLines) {
    invalidLines.clear();
    std::unordered_map<std::string, std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty()) continue;
        if (StartsWith(trimmed, "#") || StartsWith(trimmed, ";") || StartsWith(trimmed, "//")) continue;
        bool anyParsed = false;
        for (const auto& tok : ParseParamsTokens(trimmed)) {
            if (tok.empty()) continue;
            if (tok[0] != '-' && tok[0] != '?') continue;
            std::string body = tok.substr(1);
            size_t eq = body.find('=');
            std::string key = (eq == std::string::npos) ? body : body.substr(0, eq);
            std::string value = (eq == std::string::npos) ? "true" : body.substr(eq + 1);
            if (key.empty()) continue;
            out[ToLower(key)] = value;
            anyParsed = true;
        }
        if (!anyParsed) invalidLines.push_back(trimmed);
    }
    return out;
}

static void AppendLine(std::string& out, const std::string& line) {
    if (!out.empty()) out.push_back('\n');
    out += line;
}

static std::string BuildFileText(const ServerProfile& server,
                                 const std::vector<ParamDef>& defs,
                                 const std::vector<CustomDef>& customDefs,
                                 ConfigFile file) {
    std::string out;
    for (size_t i = 0; i < defs.size(); ++i) {
        const auto& def = defs[i];
        const auto& val = server.values[i];
        if (def.file != file) continue;
        if (file == ConfigFile::Params && def.cliFlag) {
            if (val.enabled) AppendLine(out, def.key);
            continue;
        }
        if (!val.enabled) continue;
        AppendLine(out, def.key + "=" + ValueToString(def, val));
    }
    for (size_t i = 0; i < customDefs.size() && i < server.customValues.size(); ++i) {
        const auto& def = customDefs[i];
        const auto& val = server.customValues[i];
        if (def.file != file) continue;
        if (!val.enabled) continue;
        AppendLine(out, def.key + "=" + ValueToString(def, val));
    }
    return out;
}

static std::string EscapeForCmd(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '"') out += "\\\"";
        else out += c;
    }
    return out;
}

static std::string Win32ErrorMessage(DWORD err) {
    if (err == 0) return {};
    char* msg = nullptr;
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD len = FormatMessageA(flags, nullptr, err, 0, (LPSTR)&msg, 0, nullptr);
    std::string out = len && msg ? std::string(msg, len) : "Unknown error";
    if (msg) LocalFree(msg);
    return out;
}

static bool EnsureSshSubsystems(std::string* errorOut) {
    static std::once_flag once;
    static bool ok = false;
    static std::string err;
    std::call_once(once, []() {
        WSADATA wsa = {};
        int wsaRc = WSAStartup(MAKEWORD(2, 2), &wsa);
        if (wsaRc != 0) {
            err = "WSAStartup failed: " + Win32ErrorMessage(wsaRc);
            return;
        }
        int sshRc = libssh2_init(0);
        if (sshRc != 0) {
            err = "libssh2_init failed.";
            return;
        }
        ok = true;
    });
    if (!ok && errorOut) {
        *errorOut = err.empty() ? "SSH subsystem init failed." : err;
    }
    return ok;
}

static int ParsePortOrDefault(const std::string& portText, int defaultPort = 22) {
    if (portText.empty()) return defaultPort;
    try {
        int port = std::stoi(portText);
        if (port > 0 && port <= 65535) return port;
    } catch (...) {}
    return defaultPort;
}

static SOCKET ConnectTcp(const std::string& host, int port, int timeoutSeconds, std::string* errorOut) {
    if (host.empty()) return INVALID_SOCKET;
    std::string portText = std::to_string(port);
    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    int rc = getaddrinfo(host.c_str(), portText.c_str(), &hints, &result);
    if (rc != 0) {
        if (errorOut) *errorOut = "DNS lookup failed.";
        return INVALID_SOCKET;
    }

    SOCKET sock = INVALID_SOCKET;
    for (addrinfo* ptr = result; ptr != nullptr; ptr = ptr->ai_next) {
        sock = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
        if (sock == INVALID_SOCKET) continue;

        if (timeoutSeconds > 0) {
            u_long nonblock = 1;
            ioctlsocket(sock, FIONBIO, &nonblock);
        }

        rc = connect(sock, ptr->ai_addr, (int)ptr->ai_addrlen);
        if (rc == 0) {
            if (timeoutSeconds > 0) {
                u_long block = 0;
                ioctlsocket(sock, FIONBIO, &block);
            }
            break;
        }

        int lastErr = WSAGetLastError();
        if (timeoutSeconds > 0 && (lastErr == WSAEWOULDBLOCK || lastErr == WSAEINPROGRESS)) {
            fd_set writefds;
            FD_ZERO(&writefds);
            FD_SET(sock, &writefds);
            timeval tv = {};
            tv.tv_sec = timeoutSeconds;
            rc = select(0, nullptr, &writefds, nullptr, &tv);
            if (rc > 0 && FD_ISSET(sock, &writefds)) {
                int sockErr = 0;
                int sockErrLen = sizeof(sockErr);
                getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&sockErr, &sockErrLen);
                if (sockErr == 0) {
                    u_long block = 0;
                    ioctlsocket(sock, FIONBIO, &block);
                    break;
                }
            }
        }

        closesocket(sock);
        sock = INVALID_SOCKET;
    }

    freeaddrinfo(result);

    if (sock == INVALID_SOCKET && errorOut) {
        int err = WSAGetLastError();
        *errorOut = "Socket connect failed: " + Win32ErrorMessage(err);
    }

    return sock;
}

static int KnownHostKeyType(int hostkeyType) {
    switch (hostkeyType) {
        case LIBSSH2_HOSTKEY_TYPE_RSA:
            return LIBSSH2_KNOWNHOST_KEY_SSHRSA;
        case LIBSSH2_HOSTKEY_TYPE_DSS:
            return LIBSSH2_KNOWNHOST_KEY_SSHDSS;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_256:
            return LIBSSH2_KNOWNHOST_KEY_ECDSA_256;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_384:
            return LIBSSH2_KNOWNHOST_KEY_ECDSA_384;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_521:
            return LIBSSH2_KNOWNHOST_KEY_ECDSA_521;
        case LIBSSH2_HOSTKEY_TYPE_ED25519:
            return LIBSSH2_KNOWNHOST_KEY_ED25519;
        default:
            return LIBSSH2_KNOWNHOST_KEY_UNKNOWN;
    }
}

static std::string KnownHostEntryName(const std::string& host, int port) {
    if (port == 22) return host;
    return "[" + host + "]:" + std::to_string(port);
}

static bool CheckKnownHostAcceptNew(LIBSSH2_SESSION* session,
                                    const std::string& host,
                                    int port,
                                    const std::string& knownHostsPath,
                                    bool* added,
                                    std::string* errorOut) {
    if (added) *added = false;
    if (!session) {
        if (errorOut) *errorOut = "SSH session not initialized.";
        return false;
    }

    size_t keyLen = 0;
    int keyType = 0;
    const char* key = libssh2_session_hostkey(session, &keyLen, &keyType);
    if (!key || keyLen == 0) {
        if (errorOut) *errorOut = "Failed to read host key.";
        return false;
    }

    LIBSSH2_KNOWNHOSTS* kh = libssh2_knownhost_init(session);
    if (!kh) {
        if (errorOut) *errorOut = "Failed to init known hosts.";
        return false;
    }

    libssh2_knownhost_readfile(kh, knownHostsPath.c_str(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);

    int typeMask = LIBSSH2_KNOWNHOST_TYPE_PLAIN | KnownHostKeyType(keyType);
    int check = libssh2_knownhost_checkp(kh, host.c_str(), port, key, keyLen, typeMask, nullptr);
    if (check == LIBSSH2_KNOWNHOST_CHECK_MATCH) {
        libssh2_knownhost_free(kh);
        return true;
    }
    if (check == LIBSSH2_KNOWNHOST_CHECK_MISMATCH) {
        if (errorOut) *errorOut = "Host key mismatch. Connection aborted.";
        libssh2_knownhost_free(kh);
        return false;
    }
    if (check == LIBSSH2_KNOWNHOST_CHECK_NOTFOUND) {
        std::string entry = KnownHostEntryName(host, port);
        int addRc = libssh2_knownhost_addc(kh, entry.c_str(), nullptr, key, keyLen,
                                           nullptr, 0, typeMask, nullptr);
        if (addRc == 0) {
            libssh2_knownhost_writefile(kh, knownHostsPath.c_str(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);
            if (added) *added = true;
            libssh2_knownhost_free(kh);
            return true;
        }
        if (errorOut) *errorOut = "Failed to store new host key.";
        libssh2_knownhost_free(kh);
        return false;
    }

    if (errorOut) *errorOut = "Known host check failed.";
    libssh2_knownhost_free(kh);
    return false;
}

static std::string LibSsh2ErrorString(LIBSSH2_SESSION* session, int rc) {
    char* msg = nullptr;
    int msgLen = 0;
    if (session) {
        libssh2_session_last_error(session, &msg, &msgLen, 0);
    }
    std::string detail = (msg && msgLen > 0) ? std::string(msg, msgLen) : "Unknown error";
    std::ostringstream oss;
    oss << "libssh2 error " << rc << ": " << detail;
    return oss.str();
}

static std::string BuildSshCredentialTarget(const SshConfig& cfg) {
    if (cfg.host.empty() || cfg.user.empty()) return {};
    std::string port = cfg.port.empty() ? "22" : cfg.port;
    return "ARKServerManager/ssh/" + cfg.user + "@" + cfg.host + ":" + port;
}

static bool ReadCredential(const std::string& target, std::string* outUser, std::string* outPassword) {
    if (target.empty()) return false;
    PCREDENTIALA cred = nullptr;
    if (!CredReadA(target.c_str(), CRED_TYPE_GENERIC, 0, &cred)) return false;
    if (outUser) {
        *outUser = cred->UserName ? cred->UserName : "";
    }
    if (outPassword) {
        const char* begin = reinterpret_cast<const char*>(cred->CredentialBlob);
        const char* end = begin + cred->CredentialBlobSize;
        outPassword->assign(begin, end);
    }
    CredFree(cred);
    return true;
}

static bool WriteCredential(const std::string& target, const std::string& user, const std::string& password) {
    if (target.empty()) return false;
    CREDENTIALA cred = {};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPSTR>(target.c_str());
    cred.UserName = const_cast<LPSTR>(user.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(password.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(password.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteA(&cred, 0) == TRUE;
}

static bool DeleteCredential(const std::string& target) {
    if (target.empty()) return false;
    return CredDeleteA(target.c_str(), CRED_TYPE_GENERIC, 0) == TRUE;
}

static bool CredentialExists(const std::string& target) {
    if (target.empty()) return false;
    PCREDENTIALA cred = nullptr;
    bool ok = CredReadA(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) == TRUE;
    if (cred) CredFree(cred);
    return ok;
}

static std::string ShellEscapeSingleQuotes(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('\'');
    for (char c : text) {
        if (c == '\'') {
            out += "'\"'\"'";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('\'');
    return out;
}

static std::string ShellEscapeDoubleQuotes(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\\' || c == '"' || c == '$' || c == '`') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

static std::string BuildShellPathExpr(const std::string& path) {
    if (path == "~") return "\"$HOME\"";
    if (StartsWith(path, "~/")) {
        std::string rest = path.substr(2);
        return "\"$HOME/" + ShellEscapeDoubleQuotes(rest) + "\"";
    }
    return ShellEscapeSingleQuotes(path);
}

static void PushHistory(std::vector<float>& values, float value, size_t maxCount) {
    if (!std::isfinite(value)) return;
    if (values.size() >= maxCount) values.erase(values.begin());
    values.push_back(value);
}

struct DashboardParsedStats {
    bool hasCpu = false;
    unsigned long long cpuTotal = 0;
    unsigned long long cpuIdle = 0;
    bool hasMem = false;
    unsigned long long memTotalKb = 0;
    unsigned long long memAvailKb = 0;
    bool hasDf = false;
    unsigned long long diskTotalKb = 0;
    unsigned long long diskUsedKb = 0;
    unsigned long long diskAvailKb = 0;
    float diskUsePercent = 0.0f;
    bool hasDisk = false;
    unsigned long long diskReadSectors = 0;
    unsigned long long diskWriteSectors = 0;
    std::string diskDevice;
};

static bool ParseCpuLine(const std::string& line, unsigned long long* total, unsigned long long* idle) {
    std::istringstream iss(line);
    std::string label;
    if (!(iss >> label)) return false;
    if (label != "cpu") return false;
    unsigned long long value = 0;
    unsigned long long totalTicks = 0;
    unsigned long long idleTicks = 0;
    int index = 0;
    while (iss >> value) {
        totalTicks += value;
        if (index == 3) idleTicks += value;
        if (index == 4) idleTicks += value;
        ++index;
    }
    if (index < 4) return false;
    if (total) *total = totalTicks;
    if (idle) *idle = idleTicks;
    return true;
}

static bool ParseMemLine(const std::string& line, unsigned long long* totalKb, unsigned long long* availKb) {
    if (StartsWith(line, "MemTotal:")) {
        std::istringstream iss(line);
        std::string label;
        unsigned long long value = 0;
        std::string unit;
        if (iss >> label >> value >> unit) {
            if (totalKb) *totalKb = value;
            return true;
        }
    } else if (StartsWith(line, "MemAvailable:")) {
        std::istringstream iss(line);
        std::string label;
        unsigned long long value = 0;
        std::string unit;
        if (iss >> label >> value >> unit) {
            if (availKb) *availKb = value;
            return true;
        }
    }
    return false;
}

static bool ParseDfLine(const std::string& line,
                        unsigned long long* totalKb,
                        unsigned long long* usedKb,
                        unsigned long long* availKb,
                        float* usePercent) {
    std::istringstream iss(line);
    std::string filesystem;
    unsigned long long total = 0;
    unsigned long long used = 0;
    unsigned long long avail = 0;
    std::string usePct;
    std::string mount;
    if (!(iss >> filesystem >> total >> used >> avail >> usePct >> mount)) return false;
    float pct = 0.0f;
    if (!usePct.empty() && usePct.back() == '%') {
        usePct.pop_back();
    }
    try { pct = std::stof(usePct); } catch (...) { pct = 0.0f; }
    if (totalKb) *totalKb = total;
    if (usedKb) *usedKb = used;
    if (availKb) *availKb = avail;
    if (usePercent) *usePercent = pct;
    return true;
}

static bool ParseDiskstatsLine(const std::string& line,
                               unsigned long long* readSectors,
                               unsigned long long* writeSectors,
                               std::string* deviceOut) {
    std::istringstream iss(line);
    unsigned long long major = 0;
    unsigned long long minor = 0;
    std::string device;
    unsigned long long reads = 0;
    unsigned long long readsMerged = 0;
    unsigned long long sectorsRead = 0;
    unsigned long long timeRead = 0;
    unsigned long long writes = 0;
    unsigned long long writesMerged = 0;
    unsigned long long sectorsWritten = 0;
    unsigned long long timeWrite = 0;
    if (!(iss >> major >> minor >> device >> reads >> readsMerged >> sectorsRead >> timeRead
              >> writes >> writesMerged >> sectorsWritten >> timeWrite)) {
        return false;
    }
    if (readSectors) *readSectors = sectorsRead;
    if (writeSectors) *writeSectors = sectorsWritten;
    if (deviceOut) *deviceOut = device;
    return true;
}

static bool ParseDashboardOutput(const std::string& output, DashboardParsedStats* statsOut) {
    if (!statsOut) return false;
    DashboardParsedStats stats;
    enum Section { None, CPU, MEM, DF, DISK };
    Section section = None;
    std::istringstream iss(output);
    std::string line;
    while (std::getline(iss, line)) {
        line = Trim(line);
        if (line.empty()) continue;
        if (line == "__CPU__") { section = CPU; continue; }
        if (line == "__MEM__") { section = MEM; continue; }
        if (line == "__DF__") { section = DF; continue; }
        if (line == "__DISK__") { section = DISK; continue; }

        switch (section) {
            case CPU:
                if (!stats.hasCpu && ParseCpuLine(line, &stats.cpuTotal, &stats.cpuIdle)) {
                    stats.hasCpu = true;
                }
                break;
            case MEM:
                if (ParseMemLine(line, &stats.memTotalKb, &stats.memAvailKb)) {
                    if (stats.memTotalKb > 0 && stats.memAvailKb > 0) stats.hasMem = true;
                }
                break;
            case DF:
                if (!stats.hasDf &&
                    ParseDfLine(line, &stats.diskTotalKb, &stats.diskUsedKb, &stats.diskAvailKb, &stats.diskUsePercent)) {
                    stats.hasDf = true;
                }
                break;
            case DISK:
                if (!stats.hasDisk &&
                    ParseDiskstatsLine(line, &stats.diskReadSectors, &stats.diskWriteSectors, &stats.diskDevice)) {
                    stats.hasDisk = true;
                }
                break;
            default:
                break;
        }
    }
    *statsOut = stats;
    return stats.hasCpu || stats.hasMem || stats.hasDf || stats.hasDisk;
}

static std::string BuildDashboardCommand(const std::string& mountPath) {
    std::string path = mountPath.empty() ? "/" : mountPath;
    std::string pathEsc = ShellEscapeSingleQuotes(path);
    std::ostringstream script;
    script << "P=" << pathEsc << "; "
           << "echo __CPU__; head -n 1 /proc/stat; "
           << "echo __MEM__; egrep \"MemTotal|MemAvailable\" /proc/meminfo; "
           << "echo __DF__; df -kP \"$P\" | tail -1; "
           << "echo __DISK__; "
           << "dev=$(df -P \"$P\" | tail -1 | tr -s ' ' | cut -d ' ' -f1); "
           << "dev=${dev##*/}; "
           << "grep -m1 \" $dev \" /proc/diskstats";
    return "sh -lc " + ShellEscapeSingleQuotes(script.str());
}

static bool ExecSshCommand(LIBSSH2_SESSION* session,
                           const std::string& command,
                           std::string* output,
                           std::string* errorOut) {
    if (!session) {
        if (errorOut) *errorOut = "SSH session missing.";
        return false;
    }
    LIBSSH2_CHANNEL* channel = libssh2_channel_open_session(session);
    if (!channel) {
        if (errorOut) *errorOut = "Failed to open SSH channel.";
        return false;
    }
    int rc = libssh2_channel_exec(channel, command.c_str());
    if (rc != 0) {
        if (errorOut) *errorOut = "SSH exec failed. " + LibSsh2ErrorString(session, rc);
        libssh2_channel_free(channel);
        return false;
    }
    std::string out;
    char buffer[4096];
    bool ok = true;
    for (;;) {
        rc = libssh2_channel_read(channel, buffer, sizeof(buffer));
        if (rc > 0) {
            out.append(buffer, rc);
        } else if (rc == 0) {
            break;
        } else if (rc == LIBSSH2_ERROR_EAGAIN) {
            Sleep(10);
        } else {
            if (errorOut) *errorOut = "SSH read failed. " + LibSsh2ErrorString(session, rc);
            ok = false;
            break;
        }
    }
    for (;;) {
        rc = libssh2_channel_read_stderr(channel, buffer, sizeof(buffer));
        if (rc > 0) {
            out.append(buffer, rc);
        } else {
            break;
        }
    }
    libssh2_channel_close(channel);
    libssh2_channel_free(channel);
    if (output) *output = out;
    return ok;
}

static std::string BuildSteamCmdInstallCommand(const std::string& installDir, int appId, bool usePreaquatica) {
    std::string dirEsc = ShellEscapeSingleQuotes(installDir);
    std::ostringstream script;
    script << "set -e; "
           << "if command -v steamcmd >/dev/null 2>&1; then "
           << "cmd=$(command -v steamcmd); "
           << "elif [ -x \"$HOME/steamcmd/steamcmd.sh\" ]; then "
           << "cmd=\"$HOME/steamcmd/steamcmd.sh\"; "
           << "else "
           << "echo \"steamcmd not found. Installing...\"; "
           << "mkdir -p \"$HOME/steamcmd\"; cd \"$HOME/steamcmd\"; "
           << "if command -v curl >/dev/null 2>&1; then "
           << "curl -sSLo steamcmd_linux.tar.gz https://steamcdn-a.akamaihd.net/client/installer/steamcmd_linux.tar.gz; "
           << "elif command -v wget >/dev/null 2>&1; then "
           << "wget -qO steamcmd_linux.tar.gz https://steamcdn-a.akamaihd.net/client/installer/steamcmd_linux.tar.gz; "
           << "elif command -v apt-get >/dev/null 2>&1; then "
           << "apt-get update -qq; apt-get install -y curl; "
           << "curl -sSLo steamcmd_linux.tar.gz https://steamcdn-a.akamaihd.net/client/installer/steamcmd_linux.tar.gz; "
           << "else "
           << "echo \"No downloader available (curl/wget).\"; exit 1; "
           << "fi; "
           << "tar -xzf steamcmd_linux.tar.gz; "
           << "cmd=\"$HOME/steamcmd/steamcmd.sh\"; "
           << "fi; "
           << "if command -v apt-get >/dev/null 2>&1; then "
           << "need32=0; "
           << "if [ ! -e /lib/ld-linux.so.2 ]; then need32=1; fi; "
           << "if [ -x \"$HOME/steamcmd/linux32/steamcmd\" ] && "
           << "ldd \"$HOME/steamcmd/linux32/steamcmd\" 2>/dev/null | grep -q \"not found\"; then need32=1; fi; "
           << "if [ \"$need32\" -eq 1 ]; then "
           << "echo \"Installing 32-bit dependencies...\"; "
           << "dpkg --add-architecture i386 >/dev/null 2>&1 || true; "
           << "apt-get update -qq; "
           << "if ! apt-get install -y --no-install-recommends libc6:i386 libstdc++6:i386 libgcc-s1:i386; then "
           << "apt-get install -y --no-install-recommends libc6-i386 lib32gcc-s1 lib32stdc++6; "
           << "fi; "
           << "if [ ! -e /lib/ld-linux.so.2 ] && [ -e /lib32/ld-linux.so.2 ]; then "
           << "ln -sf /lib32/ld-linux.so.2 /lib/ld-linux.so.2; "
           << "fi; "
           << "fi; "
           << "fi; "
           << "\"$cmd\"";
    if (appId == 376030) {
        script << " +@sSteamCmdForcePlatformType linux";
    }
    script << " +force_install_dir " << dirEsc
           << " +login anonymous +app_update " << appId;
    if (usePreaquatica) {
        script << " -beta preaquatica";
    }
    script << " validate +quit";

    return "sh -lc " + ShellEscapeSingleQuotes(script.str());
}

static void CloseSshSessionBlocking(LIBSSH2_SESSION* session, SOCKET sock) {
    if (session) {
        libssh2_session_disconnect(session, "Session closed");
        libssh2_session_free(session);
    }
    if (sock != INVALID_SOCKET) {
        closesocket(sock);
    }
}

static bool OpenSshSessionBlocking(const SshConfig& cfg,
                                   const std::string& appDataDir,
                                   LIBSSH2_SESSION** outSession,
                                   SOCKET* outSock,
                                   std::string* errorOut) {
    if (outSession) *outSession = nullptr;
    if (outSock) *outSock = INVALID_SOCKET;
    if (cfg.host.empty() || cfg.user.empty()) {
        if (errorOut) *errorOut = "SSH host/user not set.";
        return false;
    }
    std::string initErr;
    if (!EnsureSshSubsystems(&initErr)) {
        if (errorOut) *errorOut = initErr;
        return false;
    }

    int port = ParsePortOrDefault(cfg.port, 22);
    std::string connectErr;
    SOCKET sock = ConnectTcp(cfg.host, port, cfg.connectTimeout, &connectErr);
    if (sock == INVALID_SOCKET) {
        if (errorOut) *errorOut = "SSH connect failed. " + connectErr;
        return false;
    }

    LIBSSH2_SESSION* session = libssh2_session_init();
    if (!session) {
        if (errorOut) *errorOut = "Failed to initialize SSH session.";
        closesocket(sock);
        return false;
    }
    libssh2_session_set_blocking(session, 1);

    int rc = libssh2_session_handshake(session, sock);
    if (rc != 0) {
        if (errorOut) *errorOut = "SSH handshake failed. " + LibSsh2ErrorString(session, rc);
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    bool addedHost = false;
    std::string hostErr;
    std::string knownHostsPath = appDataDir + "\\known_hosts";
    if (!CheckKnownHostAcceptNew(session, cfg.host, port, knownHostsPath, &addedHost, &hostErr)) {
        if (errorOut) *errorOut = hostErr;
        libssh2_session_disconnect(session, "Host key verification failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    std::string storedPassword;
    if (cfg.autoSendPassword) {
        ReadCredential(BuildSshCredentialTarget(cfg), nullptr, &storedPassword);
    }

    bool authed = false;
    if (!cfg.passwordOnly && cfg.useKey && !cfg.keyPath.empty()) {
        const char* passphrase = storedPassword.empty() ? nullptr : storedPassword.c_str();
        rc = libssh2_userauth_publickey_fromfile(session,
                                                 cfg.user.c_str(),
                                                 nullptr,
                                                 cfg.keyPath.c_str(),
                                                 passphrase);
        if (rc == 0) authed = true;
    }
    if (!authed && cfg.autoSendPassword && !storedPassword.empty()) {
        rc = libssh2_userauth_password(session, cfg.user.c_str(), storedPassword.c_str());
        if (rc == 0) authed = true;
    }

    if (!authed) {
        if (errorOut) *errorOut = "SSH authentication failed.";
        libssh2_session_disconnect(session, "Authentication failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    if (outSession) *outSession = session;
    if (outSock) *outSock = sock;
    return true;
}

static std::string NormalizeRemotePath(std::string path) {
    while (path.size() > 1 && path.back() == '/') {
        path.pop_back();
    }
    if (path.empty()) path = "/";
    return path;
}

static std::string RemoteJoinPath(const std::string& base, const std::string& name) {
    if (base.empty() || base == "/") return "/" + name;
    if (base.back() == '/') return base + name;
    return base + "/" + name;
}

static bool LoadRemoteFolderList(const SshConfig& cfg,
                                 const std::string& appDataDir,
                                 const std::string& path,
                                 std::vector<std::string>* outDirs,
                                 std::string* resolvedPath,
                                 std::string* errorOut) {
    if (outDirs) outDirs->clear();
    std::string command;
    std::string script;
    std::string pathExpr = BuildShellPathExpr(path.empty() ? "~" : path);
    script = "P=" + pathExpr + "; "
             "cd \"$P\" 2>/dev/null || exit 3; "
             "echo __PATH__; pwd; "
             "echo __LIST__; ls -1pA --color=never";
    command = "sh -lc " + ShellEscapeSingleQuotes(script);

    LIBSSH2_SESSION* session = nullptr;
    SOCKET sock = INVALID_SOCKET;
    std::string err;
    if (!OpenSshSessionBlocking(cfg, appDataDir, &session, &sock, &err)) {
        if (errorOut) *errorOut = err;
        return false;
    }

    std::string output;
    std::string execErr;
    bool ok = ExecSshCommand(session, command, &output, &execErr);
    CloseSshSessionBlocking(session, sock);
    if (!ok) {
        if (errorOut) *errorOut = execErr.empty() ? "Remote list failed." : execErr;
        return false;
    }

    enum Section { None, Path, List };
    Section section = None;
    std::istringstream iss(output);
    std::string line;
    std::string resolved;
    std::vector<std::string> dirs;
    while (std::getline(iss, line)) {
        line = Trim(line);
        if (line == "__PATH__") {
            section = Path;
            continue;
        }
        if (line == "__LIST__") {
            section = List;
            continue;
        }
        if (line.empty()) continue;
        if (section == Path) {
            if (resolved.empty()) resolved = line;
        } else if (section == List) {
            if (!line.empty() && line.back() == '/') {
                line.pop_back();
                if (!line.empty() && line != "." && line != "..") {
                    dirs.push_back(line);
                }
            }
        }
    }
    std::sort(dirs.begin(), dirs.end(), [](const std::string& a, const std::string& b) {
        return ToLower(a) < ToLower(b);
    });
    if (resolvedPath) *resolvedPath = NormalizeRemotePath(resolved.empty() ? path : resolved);
    if (outDirs) *outDirs = std::move(dirs);
    return true;
}

static bool RemoteMkdir(const SshConfig& cfg,
                        const std::string& appDataDir,
                        const std::string& path,
                        std::string* errorOut) {
    std::string script = "mkdir -p -- " + ShellEscapeSingleQuotes(path);
    std::string command = "sh -lc " + ShellEscapeSingleQuotes(script);

    LIBSSH2_SESSION* session = nullptr;
    SOCKET sock = INVALID_SOCKET;
    std::string err;
    if (!OpenSshSessionBlocking(cfg, appDataDir, &session, &sock, &err)) {
        if (errorOut) *errorOut = err;
        return false;
    }
    std::string output;
    std::string execErr;
    bool ok = ExecSshCommand(session, command, &output, &execErr);
    CloseSshSessionBlocking(session, sock);
    if (!ok) {
        if (errorOut) *errorOut = execErr.empty() ? "mkdir failed." : execErr;
        return false;
    }
    return true;
}

static std::vector<ParamDef> BuildParamDefs() {
    struct TodoFile {
        const char* path;
        ConfigFile file;
    };
    const TodoFile files[] = {
        {"todo/command-line.md", ConfigFile::Params},
        {"todo/gameusersettings/sessionsettings.md", ConfigFile::GameUserSettings},
        {"todo/gameusersettings/serversettings.md", ConfigFile::GameUserSettings},
        {"todo/gameini/game.ini.md", ConfigFile::GameIni},
    };

    std::vector<ParamDef> defs;
    for (const auto& file : files) {
        std::ifstream in(file.path);
        if (!in) continue;
        std::string line;
        while (std::getline(in, line)) {
            TodoEntry entry;
            if (!ParseTodoLine(line, entry)) continue;
            ParamDef def;
            def.id = (int)defs.size();
            def.file = file.file;
            def.rawName = entry.name;
            def.progress = entry.progress;
            def.descPath = entry.descPath;
            def.todoPath = file.path;
            def.key = entry.name;

            if (file.file == ConfigFile::Params) {
                std::string raw = Trim(entry.name);
                size_t eq = raw.find('=');
                if (eq != std::string::npos) {
                    def.key = Trim(raw.substr(0, eq));
                    std::string after = Trim(raw.substr(eq + 1));
                    if (!after.empty()) def.placeholder = StripMarkup(after);
                    def.type = ParamType::String;
                } else {
                    def.key = raw;
                    def.cliFlag = true;
                    def.type = ParamType::Bool;
                    def.defaults.b = false;
                }
                std::string keyLower = ToLower(def.key);
                if (keyLower.find("mods") != std::string::npos || keyLower.find("mod") != std::string::npos) {
                    def.type = ParamType::StringList;
                    def.cliFlag = false;
                }
                std::string baseName = def.key;
                if (!baseName.empty() && (baseName[0] == '-' || baseName[0] == '?')) baseName.erase(0, 1);
                def.name = StripMarkup(baseName);
            } else {
                def.name = StripMarkup(entry.name);
                def.key = StripMarkup(entry.name);
            }

            ApplyDescMetadata(def);
            def.category = InferCategory(def.file, def.key, def.rawName, def.todoPath);
            ApplyHeuristics(def);
            defs.push_back(std::move(def));
        }
    }
    return defs;
}

UiApp::UiApp() {
    search_[0] = '\0';
    allViewSearch_[0] = '\0';
    appDataDir_ = GetAppDataDir();
    defs_ = BuildParamDefs();
    loadCustomSettings();
    loadProfiles();
    if (servers_.empty()) {
        servers_.push_back(makeDefaultServer("Server 1"));
        ensureCustomValues(servers_.back());
    }
    nextServerId_ = (int)servers_.size() + 1;
    lastProfilesSnapshot_ = BuildProfilesSnapshot(servers_, defs_, customDefs_);
    // Attempt auto-login once on startup if configured.
    for (size_t i = 0; i < servers_.size(); ++i) {
        auto& server = servers_[i];
        if (!server.installViaSsh) continue;
        if (!server.ssh.autoConnectOnStart) continue;
        if (server.ssh.host.empty() || server.ssh.user.empty()) continue;
        activeServer_ = (int)i;
        if (startSshSession(activeServer_, server.ssh)) {
            server.selectedParam = kSshViewId;
        }
        startDashboardSession(server);
        break;
    }
}

ServerProfile UiApp::makeDefaultServer(const std::string& name) const {
    ServerProfile s;
    s.name = name;
    s.values.resize(defs_.size());
    for (size_t i = 0; i < defs_.size(); ++i) {
        s.values[i] = defs_[i].defaults;
        s.values[i].enabled = false;
    }
    s.flavor = GameFlavor::Evolved;
    s.usePreaquatica = true;
    s.installDir.clear();
    s.installViaSsh = false;
    s.ssh.port = "22";
    s.ssh.autoSendPassword = true;
    s.ssh.autoConnectOnStart = false;
    s.ssh.usePty = true;
    s.ssh.connectTimeout = 10;
    s.ssh.verbose = false;
    s.ssh.passwordOnly = false;
    s.files.includeParams = true;
    s.files.includeGus = true;
    s.files.includeGameIni = true;
    s.customValues.resize(customDefs_.size());
    for (size_t i = 0; i < customDefs_.size(); ++i) {
        s.customValues[i] = customDefs_[i].defaults;
        s.customValues[i].enabled = false;
    }
    return s;
}

std::string UiApp::customSettingsPath() const {
    std::string dir = appDataDir_;
    if (dir.empty()) dir = ".";
    std::string customDir = dir + "\\custom_settings";
    CreateDirectoryA(customDir.c_str(), nullptr);
    return customDir + "\\definitions.txt";
}

std::string UiApp::profilesPath() const {
    std::string dir = appDataDir_;
    if (dir.empty()) dir = ".";
    return dir + "\\profiles.txt";
}

static std::string BuildProfilesSnapshot(const std::vector<ServerProfile>& servers,
                                         const std::vector<ParamDef>& defs,
                                         const std::vector<CustomDef>& customDefs) {
    std::ostringstream out;
    out << "# ARK Server Manager profiles v1\n";
    for (const auto& server : servers) {
        out << "---\n";
        out << "name=" << EscapeText(server.name) << "\n";
        out << "flavor=" << (server.flavor == GameFlavor::Ascended ? "Ascended" : "Evolved") << "\n";
        out << "usePreaquatica=" << (server.usePreaquatica ? "1" : "0") << "\n";
        out << "installDir=" << EscapeText(server.installDir) << "\n";
        out << "installViaSsh=" << (server.installViaSsh ? "1" : "0") << "\n";
        out << "ssh.host=" << EscapeText(server.ssh.host) << "\n";
        out << "ssh.port=" << EscapeText(server.ssh.port) << "\n";
        out << "ssh.user=" << EscapeText(server.ssh.user) << "\n";
        out << "ssh.useKey=" << (server.ssh.useKey ? "1" : "0") << "\n";
        out << "ssh.keyPath=" << EscapeText(server.ssh.keyPath) << "\n";
        out << "ssh.autoSendPassword=" << (server.ssh.autoSendPassword ? "1" : "0") << "\n";
        out << "ssh.autoConnectOnStart=" << (server.ssh.autoConnectOnStart ? "1" : "0") << "\n";
        out << "ssh.usePty=" << (server.ssh.usePty ? "1" : "0") << "\n";
        out << "ssh.connectTimeout=" << server.ssh.connectTimeout << "\n";
        out << "ssh.verbose=" << (server.ssh.verbose ? "1" : "0") << "\n";
        out << "ssh.passwordOnly=" << (server.ssh.passwordOnly ? "1" : "0") << "\n";

        for (size_t i = 0; i < defs.size() && i < server.values.size(); ++i) {
            const auto& val = server.values[i];
            out << "value." << i << ".enabled=" << (val.enabled ? "1" : "0") << "\n";
            out << "value." << i << ".data=" << EscapeText(ValueToString(defs[i], val)) << "\n";
        }
        for (size_t i = 0; i < customDefs.size() && i < server.customValues.size(); ++i) {
            const auto& val = server.customValues[i];
            out << "custom." << i << ".enabled=" << (val.enabled ? "1" : "0") << "\n";
            out << "custom." << i << ".data=" << EscapeText(ValueToString(customDefs[i], val)) << "\n";
        }
    }
    return out.str();
}

void UiApp::loadProfiles() {
    std::ifstream in(profilesPath());
    if (!in) return;

    servers_.clear();

    auto pushServer = [&](ServerProfile& server, bool hasData) {
        if (!hasData) return;
        ensureCustomValues(server);
        servers_.push_back(server);
    };

    ServerProfile current = makeDefaultServer("Server 1");
    bool hasServerData = false;

    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty()) continue;
        if (StartsWith(trimmed, "#")) continue;
        if (trimmed == "---") {
            pushServer(current, hasServerData);
            current = makeDefaultServer("Server " + std::to_string((int)servers_.size() + 1));
            hasServerData = false;
            continue;
        }
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Trim(trimmed.substr(0, eq));
        std::string value = UnescapeText(Trim(trimmed.substr(eq + 1)));
        if (key.empty()) continue;
        hasServerData = true;

        if (key == "name") {
            current.name = value;
        } else if (key == "flavor") {
            current.flavor = (ToLower(value).find("asc") != std::string::npos)
                             ? GameFlavor::Ascended : GameFlavor::Evolved;
        } else if (key == "usePreaquatica") {
            current.usePreaquatica = ParseBool(value);
        } else if (key == "installDir") {
            current.installDir = value;
        } else if (key == "installViaSsh") {
            current.installViaSsh = ParseBool(value);
        } else if (key == "ssh.host") {
            current.ssh.host = value;
        } else if (key == "ssh.port") {
            current.ssh.port = value;
        } else if (key == "ssh.user") {
            current.ssh.user = value;
        } else if (key == "ssh.useKey") {
            current.ssh.useKey = ParseBool(value);
        } else if (key == "ssh.keyPath") {
            current.ssh.keyPath = value;
        } else if (key == "ssh.autoSendPassword") {
            current.ssh.autoSendPassword = ParseBool(value);
        } else if (key == "ssh.autoConnectOnStart") {
            current.ssh.autoConnectOnStart = ParseBool(value);
        } else if (key == "ssh.usePty") {
            current.ssh.usePty = ParseBool(value);
        } else if (key == "ssh.connectTimeout") {
            try { current.ssh.connectTimeout = std::stoi(value); } catch (...) {}
        } else if (key == "ssh.verbose") {
            current.ssh.verbose = ParseBool(value);
        } else if (key == "ssh.passwordOnly") {
            current.ssh.passwordOnly = ParseBool(value);
        } else if (StartsWith(key, "value.")) {
            size_t dot = key.find('.', 6);
            if (dot == std::string::npos) continue;
            std::string idText = key.substr(6, dot - 6);
            std::string field = key.substr(dot + 1);
            int id = 0;
            try { id = std::stoi(idText); } catch (...) { continue; }
            if (id < 0 || id >= (int)current.values.size() || id >= (int)defs_.size()) continue;
            if (field == "enabled") {
                current.values[id].enabled = ParseBool(value);
            } else if (field == "data") {
                ParseValueInto(defs_[id].type, defs_[id].enumOptions, value, current.values[id]);
            }
        } else if (StartsWith(key, "custom.")) {
            size_t dot = key.find('.', 7);
            if (dot == std::string::npos) continue;
            std::string idText = key.substr(7, dot - 7);
            std::string field = key.substr(dot + 1);
            int id = 0;
            try { id = std::stoi(idText); } catch (...) { continue; }
            ensureCustomValues(current);
            if (id < 0 || id >= (int)current.customValues.size() || id >= (int)customDefs_.size()) continue;
            if (field == "enabled") {
                current.customValues[id].enabled = ParseBool(value);
            } else if (field == "data") {
                ParseValueInto(customDefs_[id].type, customDefs_[id].enumOptions, value, current.customValues[id]);
            }
        }
    }
    pushServer(current, hasServerData);

    if (servers_.empty()) {
        servers_.push_back(makeDefaultServer("Server 1"));
    }

    nextServerId_ = (int)servers_.size() + 1;
}

void UiApp::saveProfilesIfNeeded() {
    if (servers_.empty()) return;
    for (auto& server : servers_) {
        ensureCustomValues(server);
        if (server.values.size() != defs_.size()) {
            server.values.resize(defs_.size());
        }
    }

    unsigned long long now = GetTickCount64();
    if (now - lastProfilesCheckTick_ < 500) return;
    lastProfilesCheckTick_ = now;

    std::string snapshot = BuildProfilesSnapshot(servers_, defs_, customDefs_);
    if (snapshot == lastProfilesSnapshot_) return;

    std::ofstream out(profilesPath(), std::ios::trunc);
    if (!out) return;
    out << snapshot;
    lastProfilesSnapshot_ = std::move(snapshot);
}

void UiApp::loadCustomSettings() {
    customDefs_.clear();
    nextCustomId_ = 1;
    std::ifstream in(customSettingsPath());
    if (!in) return;
    CustomDef def;
    bool has = false;
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed == "---") {
            if (has) {
                if (def.id == 0) def.id = nextCustomId_++;
                nextCustomId_ = std::max(nextCustomId_, def.id + 1);
                customDefs_.push_back(def);
            }
            def = CustomDef();
            has = false;
            continue;
        }
        if (trimmed.empty()) continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Trim(trimmed.substr(0, eq));
        std::string value = UnescapeText(Trim(trimmed.substr(eq + 1)));
        if (key == "id") {
            try { def.id = std::stoi(value); } catch (...) { def.id = 0; }
            has = true;
        } else if (key == "name") {
            def.name = value;
            has = true;
        } else if (key == "key") {
            def.key = value;
            has = true;
        } else if (key == "file") {
            def.file = ParseFileString(value);
            has = true;
        } else if (key == "type") {
            def.type = ParseTypeString(value);
            has = true;
        } else if (key == "category") {
            def.category = value;
            has = true;
        } else if (key == "description") {
            def.description = value;
            has = true;
        } else if (key == "options") {
            def.enumOptions = SplitCsv(value);
            has = true;
        } else if (key == "default") {
            ParamValue parsed;
            if (ParseValueInto(def.type, def.enumOptions, value, parsed)) {
                def.defaults = parsed;
            }
            has = true;
        }
    }
    if (has) {
        if (def.id == 0) def.id = nextCustomId_++;
        nextCustomId_ = std::max(nextCustomId_, def.id + 1);
        customDefs_.push_back(def);
    }
}

void UiApp::saveCustomSettings() {
    std::ofstream out(customSettingsPath(), std::ios::trunc);
    if (!out) return;
    for (const auto& def : customDefs_) {
        out << "---\n";
        out << "id=" << def.id << "\n";
        out << "name=" << EscapeText(def.name) << "\n";
        out << "key=" << EscapeText(def.key) << "\n";
        out << "file=" << EscapeText(ToFileString(def.file)) << "\n";
        out << "type=" << EscapeText(ToTypeString(def.type)) << "\n";
        out << "category=" << EscapeText(def.category) << "\n";
        out << "description=" << EscapeText(def.description) << "\n";
        if (!def.enumOptions.empty()) {
            out << "options=" << EscapeText(JoinList(def.enumOptions, ",")) << "\n";
        }
        out << "default=" << EscapeText(ValueToString(def, def.defaults)) << "\n";
    }
}

void UiApp::ensureCustomValues(ServerProfile& server) {
    if (server.customValues.size() < customDefs_.size()) {
        size_t start = server.customValues.size();
        server.customValues.resize(customDefs_.size());
        for (size_t i = start; i < customDefs_.size(); ++i) {
            server.customValues[i] = customDefs_[i].defaults;
            server.customValues[i].enabled = false;
        }
    } else if (server.customValues.size() > customDefs_.size()) {
        server.customValues.resize(customDefs_.size());
    }
}

std::vector<std::string> UiApp::buildCategories(ConfigFile fileFilter) const {
    std::vector<std::string> out;
    out.push_back("All");
    for (const auto& def : defs_) {
        if (fileFilter != ConfigFile::All && def.file != fileFilter) continue;
        if (std::find(out.begin(), out.end(), def.category) == out.end()) {
            out.push_back(def.category);
        }
    }
    return out;
}

std::vector<int> UiApp::buildFilteredList(const ServerProfile& server) const {
    return buildFilteredList(server, fileFilter_, categoryFilter_, showOnlyEnabled_, showAdvanced_, search_);
}

std::vector<int> UiApp::buildFilteredList(const ServerProfile& server,
                                          ConfigFile fileFilter,
                                          const std::string& categoryFilter,
                                          bool onlyEnabled,
                                          bool showAdvanced,
                                          const char* search) const {
    std::vector<int> out;
    std::string filter = search ? search : "";
    for (size_t i = 0; i < defs_.size(); ++i) {
        const auto& def = defs_[i];
        const auto& val = server.values[i];
        if (!passesPlatformFilter(def, showASA_, showASE_)) continue;
        if (fileFilter != ConfigFile::All && def.file != fileFilter) continue;
        if (!categoryFilter.empty() && categoryFilter != "All" && def.category != categoryFilter) continue;
        if (!showAdvanced && def.advanced) continue;
        if (onlyEnabled && !val.enabled) continue;
        if (!filter.empty()) {
            if (!ContainsCaseInsensitive(def.name, filter) &&
                !ContainsCaseInsensitive(def.key, filter) &&
                !ContainsCaseInsensitive(def.category, filter)) {
                continue;
            }
        }
        out.push_back((int)i);
    }
    return out;
}

bool UiApp::passesPlatformFilter(const ParamDef& def, bool showASA, bool showASE) const {
    if (!showASA && !showASE) return false;
    bool matchASA = showASA && def.inASA;
    bool matchASE = showASE && def.inASE;
    return matchASA || matchASE;
}

const std::string& UiApp::loadDocText(const std::string& path) {
    auto it = docCache_.find(path);
    if (it != docCache_.end()) return it->second;
    std::ifstream in(path);
    if (!in) {
        docCache_[path] = "Description file not found.";
        return docCache_[path];
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    docCache_[path] = ss.str();
    return docCache_[path];
}

float UiApp::overallTodoCompletion() const {
    if (defs_.empty()) return 0.0f;
    int sum = 0;
    for (const auto& def : defs_) sum += def.progress;
    return static_cast<float>(sum) / (100.0f * defs_.size());
}

float UiApp::categoryCompletion(const std::string& category) const {
    int sum = 0;
    int count = 0;
    for (const auto& def : defs_) {
        if (category == "All" || def.category == category) {
            sum += def.progress;
            count++;
        }
    }
    if (count == 0) return 0.0f;
    return static_cast<float>(sum) / (100.0f * count);
}

void UiApp::saveTodoProgress(const ParamDef& def) {
    if (def.todoPath.empty()) return;
    std::ifstream in(def.todoPath);
    if (!in) return;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        TodoEntry entry;
        if (ParseTodoLine(line, entry)) {
            if (entry.name == def.rawName && entry.descPath == def.descPath) {
                std::ostringstream updated;
                updated << "- [ ] " << def.progress << "% " << entry.name << " (" << entry.descPath << ")";
                line = updated.str();
            }
        }
        lines.push_back(line);
    }
    in.close();
    std::ofstream out(def.todoPath, std::ios::trunc);
    if (!out) return;
    for (size_t i = 0; i < lines.size(); ++i) {
        out << lines[i];
        if (i + 1 < lines.size()) out << "\n";
    }
}

void UiApp::applyToAllServers(int paramId, const ParamValue& value) {
    for (auto& server : servers_) {
        if (paramId >= 0 && paramId < (int)server.values.size()) {
            server.values[paramId] = value;
        }
    }
}

void UiApp::applyCustomToAllServers(int customIndex, const ParamValue& value) {
    for (auto& server : servers_) {
        ensureCustomValues(server);
        if (customIndex >= 0 && customIndex < (int)server.customValues.size()) {
            server.customValues[customIndex] = value;
        }
    }
}

bool UiApp::startSshSession(int serverIndex, const SshConfig& cfg) {
    stopSshSession();
    if (cfg.host.empty() || cfg.user.empty()) return false;
    sshTerminal_.reset();

    auto appendSshLog = [this](const std::string& text) {
        std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
        sshSession_.output.append(text);
        sshSession_.hasNewOutput = true;
        sshSession_.displayDirty = true;
    };

    std::string target = BuildSshCredentialTarget(cfg);
    std::string storedPassword;
    if (cfg.autoSendPassword) {
        ReadCredential(target, nullptr, &storedPassword);
    }

    std::string initErr;
    if (!EnsureSshSubsystems(&initErr)) {
        appendSshLog(initErr + "\n");
        return false;
    }

    int port = ParsePortOrDefault(cfg.port, 22);
    std::string connectErr;
    SOCKET sock = ConnectTcp(cfg.host, port, cfg.connectTimeout, &connectErr);
    if (sock == INVALID_SOCKET) {
        appendSshLog("SSH connect failed. " + connectErr + "\n");
        return false;
    }

    LIBSSH2_SESSION* session = libssh2_session_init();
    if (!session) {
        appendSshLog("Failed to initialize SSH session.\n");
        closesocket(sock);
        return false;
    }
    if (cfg.verbose) {
        libssh2_trace(session, LIBSSH2_TRACE_TRANS | LIBSSH2_TRACE_KEX | LIBSSH2_TRACE_AUTH | LIBSSH2_TRACE_ERROR);
    }

    int rc = libssh2_session_handshake(session, sock);
    if (rc != 0) {
        appendSshLog("SSH handshake failed. " + LibSsh2ErrorString(session, rc) + "\n");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    bool addedHost = false;
    std::string hostErr;
    std::string knownHostsPath = appDataDir_ + "\\known_hosts";
    if (!CheckKnownHostAcceptNew(session, cfg.host, port, knownHostsPath, &addedHost, &hostErr)) {
        appendSshLog(hostErr + "\n");
        libssh2_session_disconnect(session, "Host key verification failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }
    if (addedHost) {
        appendSshLog("Host key not found. Accepted and stored.\n");
    }

    bool authed = false;
    if (!cfg.passwordOnly && cfg.useKey && !cfg.keyPath.empty()) {
        const char* passphrase = storedPassword.empty() ? nullptr : storedPassword.c_str();
        rc = libssh2_userauth_publickey_fromfile(session,
                                                 cfg.user.c_str(),
                                                 nullptr,
                                                 cfg.keyPath.c_str(),
                                                 passphrase);
        if (rc == 0) {
            authed = true;
        } else {
            appendSshLog("Public key auth failed. " + LibSsh2ErrorString(session, rc) + "\n");
        }
    }

    if (!authed && cfg.autoSendPassword && !storedPassword.empty()) {
        rc = libssh2_userauth_password(session, cfg.user.c_str(), storedPassword.c_str());
        if (rc == 0) {
            authed = true;
        } else {
            appendSshLog("Password auth failed. " + LibSsh2ErrorString(session, rc) + "\n");
        }
    }

    if (!authed) {
        appendSshLog("Authentication failed. Store a password or key and reconnect.\n");
        libssh2_session_disconnect(session, "Authentication failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    LIBSSH2_CHANNEL* channel = libssh2_channel_open_session(session);
    if (!channel) {
        appendSshLog("Failed to open SSH channel.\n");
        libssh2_session_disconnect(session, "Channel open failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    const char* termName = "xterm-256color";
    bool ptyOk = (libssh2_channel_request_pty_ex(channel,
                                                 termName,
                                                 static_cast<unsigned int>(strlen(termName)),
                                                 nullptr,
                                                 0,
                                                 120,
                                                 30,
                                                 0,
                                                 0) == 0);
    if (!ptyOk) {
        appendSshLog("PTY request failed; continuing without PTY.\n");
    }

    rc = libssh2_channel_shell(channel);
    if (rc != 0) {
        appendSshLog("Failed to start shell. " + LibSsh2ErrorString(session, rc) + "\n");
        libssh2_channel_free(channel);
        libssh2_session_disconnect(session, "Shell start failed");
        libssh2_session_free(session);
        closesocket(sock);
        return false;
    }

    libssh2_session_set_blocking(session, 0);

    sshSession_.active = true;
    sshSession_.connecting = false;
    sshSession_.serverIndex = serverIndex;
    sshSession_.socket = static_cast<uintptr_t>(sock);
    sshSession_.session = session;
    sshSession_.channel = channel;
    sshSession_.stop = false;
    sshSession_.hasNewOutput = true;
    sshSession_.displayDirty = true;
    sshSession_.passwordToSend = storedPassword;
    sshSession_.autoPasswordAttempts = 0;
    sshSession_.usedPty = ptyOk;
    sshSession_.receivedData = false;
    sshSession_.hintShown = false;
    sshSession_.startTick = GetTickCount64();
    sshSession_.awaitingPassword = false;
    sshSession_.terminalFocused = true;
    sshSession_.captureText.clear();
    {
        std::lock_guard<std::mutex> lock(sshSession_.inputMutex);
        sshSession_.inputQueue.clear();
    }

    {
        std::ostringstream banner;
        banner << "Connecting to " << cfg.user << "@" << cfg.host;
        if (!cfg.port.empty()) banner << ":" << cfg.port;
        banner << "... ";
        banner << (ptyOk ? "[PTY]\n" : "[NO-PTY]\n");
        appendSshLog(banner.str());
    }

    sshSession_.ioThread = std::thread([this]() {
        LIBSSH2_SESSION* session = reinterpret_cast<LIBSSH2_SESSION*>(sshSession_.session);
        LIBSSH2_CHANNEL* channel = reinterpret_cast<LIBSSH2_CHANNEL*>(sshSession_.channel);
        char buffer[4096];
        while (!sshSession_.stop) {
            bool didWork = false;
            for (;;) {
                int rc = libssh2_channel_read(channel, buffer, (int)sizeof(buffer));
                if (rc > 0) {
                    didWork = true;
                    std::string chunk(buffer, buffer + rc);
                    {
                        std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
                        sshSession_.output.append(chunk);
                        sshSession_.receivedData = true;
                        sshSession_.hasNewOutput = true;
                        sshSession_.displayDirty = true;
                    }
                } else if (rc == LIBSSH2_ERROR_EAGAIN) {
                    break;
                } else if (rc < 0) {
                    std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
                    sshSession_.output.append("SSH read error. " + LibSsh2ErrorString(session, rc) + "\n");
                    sshSession_.hasNewOutput = true;
                    sshSession_.displayDirty = true;
                    sshSession_.stop = true;
                    break;
                } else {
                    break;
                }
            }

            std::string toSend;
            {
                std::lock_guard<std::mutex> lock(sshSession_.inputMutex);
                if (!sshSession_.inputQueue.empty()) {
                    toSend.swap(sshSession_.inputQueue);
                }
            }
            if (!toSend.empty()) {
                didWork = true;
                size_t offset = 0;
                while (offset < toSend.size() && !sshSession_.stop) {
                    int rc = libssh2_channel_write(channel, toSend.data() + offset, (int)(toSend.size() - offset));
                    if (rc > 0) {
                        offset += (size_t)rc;
                    } else if (rc == LIBSSH2_ERROR_EAGAIN) {
                        Sleep(1);
                    } else {
                        std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
                        sshSession_.output.append("SSH write error. " + LibSsh2ErrorString(session, rc) + "\n");
                        sshSession_.hasNewOutput = true;
                        sshSession_.displayDirty = true;
                        sshSession_.stop = true;
                        break;
                    }
                }
            }

            if (libssh2_channel_eof(channel)) {
                break;
            }
            if (!didWork) {
                Sleep(10);
            }
        }
        sshSession_.active = false;
    });

    return true;
}

void UiApp::stopSshSession() {
    sshSession_.stop = true;
    const uintptr_t invalidSock = static_cast<uintptr_t>(INVALID_SOCKET);
    SOCKET sock = (sshSession_.socket != invalidSock) ? static_cast<SOCKET>(sshSession_.socket) : INVALID_SOCKET;
    if (sock != INVALID_SOCKET) {
        shutdown(sock, SD_BOTH);
    }
    if (sshSession_.ioThread.joinable()) {
        sshSession_.ioThread.join();
    }

    LIBSSH2_CHANNEL* channel = reinterpret_cast<LIBSSH2_CHANNEL*>(sshSession_.channel);
    if (channel) {
        libssh2_channel_close(channel);
        libssh2_channel_free(channel);
        sshSession_.channel = nullptr;
    }
    LIBSSH2_SESSION* session = reinterpret_cast<LIBSSH2_SESSION*>(sshSession_.session);
    if (session) {
        libssh2_session_disconnect(session, "Client disconnect");
        libssh2_session_free(session);
        sshSession_.session = nullptr;
    }
    if (sock != INVALID_SOCKET) {
        closesocket(sock);
    }
    sshSession_.socket = invalidSock;

    sshSession_.active = false;
    sshSession_.connecting = false;
    sshSession_.serverIndex = -1;
    sshSession_.passwordToSend.clear();
    sshSession_.autoPasswordAttempts = 0;
    sshSession_.usedPty = false;
    sshSession_.receivedData = false;
    sshSession_.hintShown = false;
    sshSession_.startTick = 0;
    sshSession_.awaitingPassword = false;
    sshSession_.terminalFocused = false;
    sshSession_.captureText.clear();
    {
        std::lock_guard<std::mutex> lock(sshSession_.inputMutex);
        sshSession_.inputQueue.clear();
    }
}

void UiApp::sendSshLine(const std::string& line) {
    sendSshRaw(line + "\r\n");
}

void UiApp::sendSshRaw(const std::string& bytes) {
    if (bytes.empty()) return;
    if (!sshSession_.active) {
        DebugLogBytes("send_drop", bytes.data(), bytes.size());
        return;
    }
    DebugLogBytes("send", bytes.data(), bytes.size());
    {
        std::lock_guard<std::mutex> lock(sshSession_.inputMutex);
        sshSession_.inputQueue.append(bytes);
    }
}

void UiApp::stopDashboardSession(bool manual) {
    if (!dashboard_.running) {
        if (manual) {
            std::lock_guard<std::mutex> lock(dashboard_.mutex);
            dashboard_.manualStop = true;
            dashboard_.status = "Stopped";
            dashboard_.connected = false;
        }
        return;
    }
    dashboard_.stop = true;
    if (dashboard_.thread.joinable()) {
        dashboard_.thread.join();
    }
    dashboard_.running = false;
    dashboard_.serverIndex = -1;
    {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        dashboard_.connected = false;
        dashboard_.status = "Stopped";
        dashboard_.manualStop = manual;
    }
}

void UiApp::startDashboardSession(ServerProfile& server) {
    stopDashboardSession(false);
    if (!server.installViaSsh || server.ssh.host.empty() || server.ssh.user.empty()) {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        dashboard_.status = "SSH not configured.";
        dashboard_.connected = false;
        return;
    }

    dashboard_.stop = false;
    dashboard_.running = true;
    dashboard_.serverIndex = activeServer_;
    dashboard_.mountPath = server.installDir.empty() ? "/" : server.installDir;
    {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        dashboard_.status = "Connecting...";
        dashboard_.connected = false;
        dashboard_.manualStop = false;
        dashboard_.cpuHistory.clear();
        dashboard_.ramHistory.clear();
        dashboard_.diskUsageHistory.clear();
        dashboard_.diskReadHistory.clear();
        dashboard_.diskWriteHistory.clear();
        dashboard_.freeGbHistory.clear();
        dashboard_.lastSampleTick = 0;
        dashboard_.lastCpuTotal = 0;
        dashboard_.lastCpuIdle = 0;
        dashboard_.lastDiskReadSectors = 0;
        dashboard_.lastDiskWriteSectors = 0;
        dashboard_.haveCpu = false;
        dashboard_.haveDisk = false;
        dashboard_.lastCpu = 0.0f;
        dashboard_.lastRam = 0.0f;
        dashboard_.lastDiskUsage = 0.0f;
        dashboard_.lastDiskRead = 0.0f;
        dashboard_.lastDiskWrite = 0.0f;
        dashboard_.lastFreeGb = 0.0f;
    }

    SshConfig cfg = server.ssh;
    std::string mountPath = dashboard_.mountPath;
    std::string appDataDir = appDataDir_;
    dashboard_.thread = std::thread([this, cfg, mountPath, appDataDir]() {
        const int pollMs = 1000;
        const int reconnectDelayMs = 2000;
        const size_t maxHistory = 120;

        auto setStatus = [this](const std::string& text, bool connected) {
            std::lock_guard<std::mutex> lock(dashboard_.mutex);
            dashboard_.status = text;
            dashboard_.connected = connected;
        };

        auto sleepWithStop = [this](int totalMs) {
            const int step = 50;
            int elapsed = 0;
            while (elapsed < totalMs && !dashboard_.stop) {
                Sleep(step);
                elapsed += step;
            }
        };

        while (!dashboard_.stop) {
            std::string initErr;
            if (!EnsureSshSubsystems(&initErr)) {
                setStatus(initErr, false);
                sleepWithStop(reconnectDelayMs);
                continue;
            }

            int port = ParsePortOrDefault(cfg.port, 22);
            std::string connectErr;
            SOCKET sock = ConnectTcp(cfg.host, port, cfg.connectTimeout, &connectErr);
            if (sock == INVALID_SOCKET) {
                setStatus("SSH connect failed. " + connectErr, false);
                sleepWithStop(reconnectDelayMs);
                continue;
            }

            LIBSSH2_SESSION* session = libssh2_session_init();
            if (!session) {
                setStatus("Failed to initialize SSH session.", false);
                closesocket(sock);
                sleepWithStop(reconnectDelayMs);
                continue;
            }
            libssh2_session_set_blocking(session, 1);

            int rc = libssh2_session_handshake(session, sock);
            if (rc != 0) {
                setStatus("SSH handshake failed. " + LibSsh2ErrorString(session, rc), false);
                libssh2_session_free(session);
                closesocket(sock);
                sleepWithStop(reconnectDelayMs);
                continue;
            }

            bool addedHost = false;
            std::string hostErr;
            std::string knownHostsPath = appDataDir + "\\known_hosts";
            if (!CheckKnownHostAcceptNew(session, cfg.host, port, knownHostsPath, &addedHost, &hostErr)) {
                setStatus(hostErr, false);
                libssh2_session_disconnect(session, "Host key verification failed");
                libssh2_session_free(session);
                closesocket(sock);
                sleepWithStop(reconnectDelayMs);
                continue;
            }

            std::string storedPassword;
            if (cfg.autoSendPassword) {
                ReadCredential(BuildSshCredentialTarget(cfg), nullptr, &storedPassword);
            }

            bool authed = false;
            if (!cfg.passwordOnly && cfg.useKey && !cfg.keyPath.empty()) {
                const char* passphrase = storedPassword.empty() ? nullptr : storedPassword.c_str();
                rc = libssh2_userauth_publickey_fromfile(session,
                                                         cfg.user.c_str(),
                                                         nullptr,
                                                         cfg.keyPath.c_str(),
                                                         passphrase);
                if (rc == 0) authed = true;
            }
            if (!authed && cfg.autoSendPassword && !storedPassword.empty()) {
                rc = libssh2_userauth_password(session, cfg.user.c_str(), storedPassword.c_str());
                if (rc == 0) authed = true;
            }
            if (!authed) {
                setStatus("SSH authentication failed.", false);
                libssh2_session_disconnect(session, "Authentication failed");
                libssh2_session_free(session);
                closesocket(sock);
                sleepWithStop(reconnectDelayMs);
                continue;
            }

            setStatus("Connected", true);

            while (!dashboard_.stop) {
                std::string output;
                std::string execErr;
                std::string command = BuildDashboardCommand(mountPath);
                if (!ExecSshCommand(session, command, &output, &execErr)) {
                    setStatus(execErr.empty() ? "Metrics command failed." : execErr, false);
                    break;
                }

                DashboardParsedStats stats;
                if (ParseDashboardOutput(output, &stats)) {
                    unsigned long long now = GetTickCount64();
                    double dt = 0.0;
                    {
                        std::lock_guard<std::mutex> lock(dashboard_.mutex);
                        if (dashboard_.lastSampleTick != 0) {
                            dt = static_cast<double>(now - dashboard_.lastSampleTick) / 1000.0;
                        }
                        dashboard_.lastSampleTick = now;
                    }

                    float cpuPercent = 0.0f;
                    float ramPercent = 0.0f;
                    float diskUsage = 0.0f;
                    float freeGb = 0.0f;
                    float readMb = 0.0f;
                    float writeMb = 0.0f;
                    {
                        std::lock_guard<std::mutex> lock(dashboard_.mutex);
                        cpuPercent = dashboard_.lastCpu;
                        ramPercent = dashboard_.lastRam;
                        diskUsage = dashboard_.lastDiskUsage;
                        freeGb = dashboard_.lastFreeGb;
                        readMb = dashboard_.lastDiskRead;
                        writeMb = dashboard_.lastDiskWrite;
                    }

                    if (stats.hasCpu) {
                        std::lock_guard<std::mutex> lock(dashboard_.mutex);
                        if (dashboard_.haveCpu) {
                            unsigned long long totalDelta = stats.cpuTotal - dashboard_.lastCpuTotal;
                            unsigned long long idleDelta = stats.cpuIdle - dashboard_.lastCpuIdle;
                            if (totalDelta > 0) {
                                cpuPercent = 100.0f * (1.0f - static_cast<float>(idleDelta) /
                                                     static_cast<float>(totalDelta));
                            }
                        }
                        dashboard_.lastCpuTotal = stats.cpuTotal;
                        dashboard_.lastCpuIdle = stats.cpuIdle;
                        dashboard_.haveCpu = true;
                    }

                    if (stats.hasMem && stats.memTotalKb > 0) {
                        float used = 1.0f - (static_cast<float>(stats.memAvailKb) /
                                             static_cast<float>(stats.memTotalKb));
                        ramPercent = std::max(0.0f, std::min(100.0f, used * 100.0f));
                    }

                    if (stats.hasDf) {
                        diskUsage = stats.diskUsePercent;
                        freeGb = static_cast<float>(stats.diskAvailKb) / (1024.0f * 1024.0f);
                    }

                    if (stats.hasDisk && dt > 0.0) {
                        std::lock_guard<std::mutex> lock(dashboard_.mutex);
                        if (dashboard_.haveDisk) {
                            unsigned long long readDelta = stats.diskReadSectors - dashboard_.lastDiskReadSectors;
                            unsigned long long writeDelta = stats.diskWriteSectors - dashboard_.lastDiskWriteSectors;
                            double readBytes = static_cast<double>(readDelta) * 512.0;
                            double writeBytes = static_cast<double>(writeDelta) * 512.0;
                            readMb = static_cast<float>(readBytes / (1024.0 * 1024.0) / dt);
                            writeMb = static_cast<float>(writeBytes / (1024.0 * 1024.0) / dt);
                        }
                        dashboard_.lastDiskReadSectors = stats.diskReadSectors;
                        dashboard_.lastDiskWriteSectors = stats.diskWriteSectors;
                        dashboard_.haveDisk = true;
                    }

                    {
                        std::lock_guard<std::mutex> lock(dashboard_.mutex);
                        dashboard_.lastCpu = cpuPercent;
                        dashboard_.lastRam = ramPercent;
                        dashboard_.lastDiskUsage = diskUsage;
                        dashboard_.lastDiskRead = readMb;
                        dashboard_.lastDiskWrite = writeMb;
                        dashboard_.lastFreeGb = freeGb;
                        if (!stats.diskDevice.empty()) dashboard_.diskDevice = stats.diskDevice;

                        PushHistory(dashboard_.cpuHistory, cpuPercent, maxHistory);
                        PushHistory(dashboard_.ramHistory, ramPercent, maxHistory);
                        PushHistory(dashboard_.diskUsageHistory, diskUsage, maxHistory);
                        PushHistory(dashboard_.diskReadHistory, readMb, maxHistory);
                        PushHistory(dashboard_.diskWriteHistory, writeMb, maxHistory);
                        PushHistory(dashboard_.freeGbHistory, freeGb, maxHistory);
                    }
                }

                sleepWithStop(pollMs);
            }

            libssh2_session_disconnect(session, "Dashboard done");
            libssh2_session_free(session);
            closesocket(sock);

            if (!dashboard_.stop) {
                setStatus("Disconnected. Reconnecting...", false);
                sleepWithStop(reconnectDelayMs);
            }
        }
    });
}

void UiApp::resetToDefault(int paramId, ParamValue& value) {
    if (paramId < 0 || paramId >= (int)defs_.size()) return;
    value = defs_[paramId].defaults;
    value.enabled = false;
}

void UiApp::resetCustomToDefault(const CustomDef& def, ParamValue& value) {
    value = def.defaults;
    value.enabled = false;
}

void UiApp::drawTopBar() {
    titleBarHeight_ = 0.0f;
    titleBarHovered_ = false;
    if (ImGui::BeginMainMenuBar()) {
        ImVec2 barSize = ImGui::GetWindowSize();
        titleBarHeight_ = barSize.y;
        bool blockDrag = false;
        ImGui::TextUnformatted("ARK Server Manager");
        ImGui::Separator();
        if (!servers_.empty() && activeServer_ >= 0 && activeServer_ < (int)servers_.size()) {
            ImGui::Text("Active: %s", servers_[activeServer_].name.c_str());
        }
        ImGui::Separator();
        if (!servers_.empty()) {
            int enabledCount = 0;
            for (const auto& v : servers_[activeServer_].values) {
                if (v.enabled) enabledCount++;
            }
            ImGui::Text("Overrides: %d/%d", enabledCount, (int)defs_.size());
        }
        ImGui::Separator();
        ImGui::Text("TODO: %.0f%%", overallTodoCompletion() * 100.0f);

        float buttonSize = ImGui::GetFrameHeight();
        float padding = ImGui::GetStyle().ItemSpacing.x;
        float total = buttonSize * 2.0f + padding;
        float rightPos = ImGui::GetWindowWidth() - total - ImGui::GetStyle().WindowPadding.x;
        if (rightPos > ImGui::GetCursorPosX()) {
            ImGui::SameLine(rightPos);
        }

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        if (ImGui::Button("_", ImVec2(buttonSize, buttonSize))) {
            if (windowHandle_) {
                ShowWindow(reinterpret_cast<HWND>(windowHandle_), SW_MINIMIZE);
            }
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) blockDrag = true;
        ImGui::SameLine();
        if (ImGui::Button("X", ImVec2(buttonSize, buttonSize))) {
            if (windowHandle_) {
                PostMessage(reinterpret_cast<HWND>(windowHandle_), WM_CLOSE, 0, 0);
            }
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) blockDrag = true;
        ImGui::PopStyleVar();

        titleBarHovered_ = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && !blockDrag;
        ImGui::EndMainMenuBar();
    }
}

void UiApp::drawServerTabs() {
    if (ImGui::BeginTabBar("ServerTabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_AutoSelectNewTabs)) {
        for (int i = 0; i < (int)servers_.size(); ++i) {
            bool open = true;
            std::string label = servers_[i].name + "###server" + std::to_string(i);
            if (ImGui::BeginTabItem(label.c_str(), &open)) {
                activeServer_ = i;
                drawServerWorkspace(servers_[i]);
                ImGui::EndTabItem();
            }
            if (!open) {
                pendingClose_ = i;
            }
        }
        if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip)) {
            std::string name = "Server " + std::to_string(nextServerId_++);
            servers_.push_back(makeDefaultServer(name));
            activeServer_ = (int)servers_.size() - 1;
        }
        ImGui::EndTabBar();
    }

    if (pendingClose_ >= 0) {
        ImGui::OpenPopup("Remove Server?");
        if (ImGui::BeginPopupModal("Remove Server?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            const char* target = (pendingClose_ >= 0 && pendingClose_ < (int)servers_.size())
                                 ? servers_[pendingClose_].name.c_str()
                                 : "this server";
            ImGui::Text("Delete %s? This cannot be undone.", target);
            ImGui::Separator();
            if (ImGui::Button("Delete")) {
                if (pendingClose_ >= 0 && pendingClose_ < (int)servers_.size()) {
                    servers_.erase(servers_.begin() + pendingClose_);
                    if (servers_.empty()) {
                        servers_.push_back(makeDefaultServer("Server 1"));
                        activeServer_ = 0;
                        nextServerId_ = 2;
                    } else {
                        activeServer_ = std::min(activeServer_, (int)servers_.size() - 1);
                    }
                }
                pendingClose_ = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                pendingClose_ = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }
}

void UiApp::drawNavPanel(ServerProfile& server, const std::vector<int>& filtered) {
    static constexpr int kAppIdEvolved = 376030;
    static constexpr int kAppIdAscended = 2430930;
    ImGui::BeginChild("NavPanel", ImVec2(0, 0), true);
    ImGui::TextUnformatted("Server Profile");
    ImGui::PushItemWidth(-1);
    InputTextString("##servername", &server.name);
    ImGui::PopItemWidth();

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::CollapsingHeader("Install", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Game");
        ImGui::SameLine();
        if (ImGui::RadioButton("Evolved (ASE)", server.flavor == GameFlavor::Evolved)) {
            server.flavor = GameFlavor::Evolved;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Ascended (ASA)", server.flavor == GameFlavor::Ascended)) {
            server.flavor = GameFlavor::Ascended;
        }

        ImGui::Spacing();
        ImGui::TextDisabled("Install mode");
        ImGui::SameLine();
        if (ImGui::RadioButton("Local", !server.installViaSsh)) {
            server.installViaSsh = false;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("SSH", server.installViaSsh)) {
            server.installViaSsh = true;
        }

        bool preaquaticaAllowed = (server.flavor == GameFlavor::Evolved);
        if (!preaquaticaAllowed && server.usePreaquatica) {
            server.usePreaquatica = false;
        }
        if (!preaquaticaAllowed) ImGui::BeginDisabled();
        ImGui::Checkbox("Use preaquatica (ASE)", &server.usePreaquatica);
        if (!preaquaticaAllowed) ImGui::EndDisabled();

        ImGui::PushItemWidth(-1);
        if (server.installViaSsh) {
            InputTextWithHintString("##installdir", "Remote install path...", &server.installDir);
        } else {
            InputTextWithHintString("##installdir", "Choose install folder...", &server.installDir);
        }
        ImGui::PopItemWidth();

        if (server.installViaSsh) {
            bool canAuto = !server.ssh.host.empty() && !server.ssh.user.empty();
            bool disableAuto = !canAuto && !server.ssh.autoConnectOnStart;
            if (disableAuto) ImGui::BeginDisabled();
            ImGui::Checkbox("Auto-login SSH on startup", &server.ssh.autoConnectOnStart);
            if (disableAuto) ImGui::EndDisabled();
            if (!canAuto) {
                ImGui::TextDisabled("Set SSH host and user in the Remote Terminal tab.");
            }
        }

        if (ImGui::Button("Change folder")) {
            openFolderPicker(activeServer_, false, 0);
        }
        ImGui::SameLine();
        if (ImGui::Button("Install / Update")) {
            int appId = (server.flavor == GameFlavor::Ascended) ? kAppIdAscended : kAppIdEvolved;
            bool usePreaquatica = server.usePreaquatica && (server.flavor == GameFlavor::Evolved);
            if (server.installViaSsh) {
                if (server.ssh.host.empty() || server.ssh.user.empty()) {
                    if (windowHandle_) {
                        MessageBoxA(reinterpret_cast<HWND>(windowHandle_),
                                    "Set SSH host and user first.",
                                    "SSH required",
                                    MB_OK | MB_ICONINFORMATION);
                    }
                } else if (server.installDir.empty()) {
                    if (windowHandle_) {
                        MessageBoxA(reinterpret_cast<HWND>(windowHandle_),
                                    "Set a remote install path first.",
                                    "Install path required",
                                    MB_OK | MB_ICONINFORMATION);
                    }
                } else {
                    std::string remote = BuildSteamCmdInstallCommand(server.installDir, appId, usePreaquatica);
                    if (sshSession_.active && sshSession_.serverIndex == activeServer_) {
                        sendSshLine(remote);
                        server.selectedParam = kSshViewId;
                    } else {
                        if (startSshSession(activeServer_, server.ssh)) {
                            sendSshLine(remote);
                            server.selectedParam = kSshViewId;
                        } else if (windowHandle_) {
                            MessageBoxA(reinterpret_cast<HWND>(windowHandle_),
                                        "Failed to start SSH session. Check host/user and credentials.",
                                        "SSH failed",
                                        MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } else {
                if (server.installDir.empty()) {
                    openFolderPicker(activeServer_, true, appId);
                } else if (windowHandle_) {
                    LaunchSteamCmdInstall(reinterpret_cast<HWND>(windowHandle_), server.installDir, appId, usePreaquatica);
                }
            }
        }

        int appId = (server.flavor == GameFlavor::Ascended) ? kAppIdAscended : kAppIdEvolved;
        ImGui::TextDisabled("Steam App ID: %d", appId);
    }

    if (ImGui::CollapsingHeader("Files", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Selectable("All", fileFilter_ == ConfigFile::All, 0, ImVec2(40, 0))) fileFilter_ = ConfigFile::All;
        ImGui::SameLine();
        if (ImGui::Selectable("Params", fileFilter_ == ConfigFile::Params, 0, ImVec2(60, 0))) fileFilter_ = ConfigFile::Params;
        ImGui::SameLine();
        if (ImGui::Selectable("GUS", fileFilter_ == ConfigFile::GameUserSettings, 0, ImVec2(50, 0))) fileFilter_ = ConfigFile::GameUserSettings;
        ImGui::SameLine();
        if (ImGui::Selectable("Game.ini", fileFilter_ == ConfigFile::GameIni, 0, ImVec2(70, 0))) fileFilter_ = ConfigFile::GameIni;
    }

    if (ImGui::CollapsingHeader("Views", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Selectable("Dashboard##view_dashboard", server.selectedParam == kDashboardViewId)) {
            server.selectedParam = kDashboardViewId;
            server.selectedCustom = -1;
        }
        if (ImGui::Selectable("All View##view_all", server.selectedParam == kAllViewId)) {
            server.selectedParam = kAllViewId;
            server.selectedCustom = -1;
        }
        if (ImGui::Selectable("Files##view_files", server.selectedParam == kFilesViewId)) {
            server.selectedParam = kFilesViewId;
            server.selectedCustom = -1;
            server.files.includeParams = true;
            server.files.includeGus = true;
            server.files.includeGameIni = true;
        }
        if (ImGui::Selectable("Terminal##view_terminal", server.selectedParam == kSshViewId)) {
            server.selectedParam = kSshViewId;
            server.selectedCustom = -1;
        }
    }

    if (ImGui::CollapsingHeader("Categories", ImGuiTreeNodeFlags_DefaultOpen)) {
    auto categories = buildCategories(fileFilter_);
    if (std::find(categories.begin(), categories.end(), categoryFilter_) == categories.end()) {
        categoryFilter_ = "All";
    }
    if (ImGui::BeginChild("CategoryList", ImVec2(0, 160), true)) {
        for (const auto& cat : categories) {
            int count = 0;
            for (const auto& def : defs_) {
                if (fileFilter_ != ConfigFile::All && def.file != fileFilter_) continue;
                if (def.category == cat || cat == "All") count++;
            }
            bool selected = (categoryFilter_ == cat || (categoryFilter_.empty() && cat == "All"));
            if (ImGui::Selectable((cat + "###cat" + cat).c_str(), selected)) {
                categoryFilter_ = cat;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%d  %.0f%%", count, categoryCompletion(cat) * 100.0f);
        }
    }
    ImGui::EndChild();
    }

    if (ImGui::CollapsingHeader("Search & Filters", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::InputTextWithHint("##search", "Search parameters, keys, categories...", search_, sizeof(search_));
        ImGui::Checkbox("Only enabled", &showOnlyEnabled_);
        ImGui::SameLine();
        ImGui::Checkbox("Show advanced", &showAdvanced_);
        ImGui::SameLine();
        ImGui::Checkbox("ASA", &showASA_);
        ImGui::SameLine();
        ImGui::Checkbox("ASE", &showASE_);
    }

    if (ImGui::CollapsingHeader("Parameters", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Parameters (%d)", (int)filtered.size());
        if (ImGui::BeginChild("ParamList", ImVec2(0, 0), true)) {
            int columnCount = (fileFilter_ == ConfigFile::All) ? 4 : 3;
            if (ImGui::BeginTable("ParamTable", columnCount,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                              ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Set", ImGuiTableColumnFlags_WidthFixed, 42.0f);
            ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            if (fileFilter_ == ConfigFile::All) {
                ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthFixed, 110.0f);
            }
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableHeadersRow();
            for (int idx : filtered) {
                const auto& def = defs_[idx];
                auto& val = server.values[idx];
                ImGui::TableNextRow();
                int col = 0;
                ImGui::TableSetColumnIndex(col++);
                ImGui::Checkbox(("##set" + std::to_string(idx)).c_str(), &val.enabled);
                ImGui::TableSetColumnIndex(col++);
                bool selected = (server.selectedParam == idx);
                if (ImGui::Selectable((def.name + "###param" + std::to_string(idx)).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                    server.selectedParam = idx;
                    server.selectedCustom = -1;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", def.key.c_str());
                }
                if (fileFilter_ == ConfigFile::All) {
                    ImGui::TableSetColumnIndex(col++);
                    ImGui::TextDisabled("%s", FileLabel(def.file));
                }
                ImGui::TableSetColumnIndex(col);
                ImGui::TextDisabled("%s", TypeLabel(def.type));
            }
            ImGui::EndTable();
        }
        }
        ImGui::EndChild();
    }

    if (ImGui::CollapsingHeader("Custom Parameters", ImGuiTreeNodeFlags_DefaultOpen)) {
        ensureCustomValues(server);
        static int pendingCustomDelete = -1;
        static int pendingCustomDeleteId = 0;
        static bool deleteAllBeeped = false;
        static bool requestDeleteOnePopup = false;
        static bool requestDeleteAllPopup = false;
        static bool requestDeleteAllConfirmPopup = false;

        auto deleteCustomAt = [&](int index) {
            if (index < 0 || index >= (int)customDefs_.size()) return;
            customDefs_.erase(customDefs_.begin() + index);
            for (auto& s : servers_) {
                if (index >= 0 && index < (int)s.customValues.size()) {
                    s.customValues.erase(s.customValues.begin() + index);
                }
                if (s.selectedCustom == index) {
                    s.selectedCustom = -1;
                    if (s.selectedParam == kCustomViewId) s.selectedParam = -1;
                } else if (s.selectedCustom > index) {
                    s.selectedCustom--;
                }
            }
            saveCustomSettings();
        };

        if (ImGui::Button("+ Add")) {
            CustomDef def;
            def.id = nextCustomId_++;
            def.name = "Custom Parameter";
            def.key = "CustomParameter";
            def.file = ConfigFile::GameUserSettings;
            def.type = ParamType::String;
            def.category = "Custom";
            def.description = "Describe what this parameter does.";
            customDefs_.push_back(def);
            for (auto& s : servers_) {
                ensureCustomValues(s);
            }
            saveCustomSettings();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(customDefs_.empty());
        if (ImGui::Button("Delete All")) {
            requestDeleteAllPopup = true;
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        if (ImGui::BeginChild("CustomList", ImVec2(0, 160), true)) {
            if (ImGui::BeginTable("CustomTable", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders)) {
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthFixed, 90.0f);
                ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableSetupColumn("X", ImGuiTableColumnFlags_WidthFixed, 26.0f);
                ImGui::TableHeadersRow();
                for (int i = 0; i < (int)customDefs_.size(); ++i) {
                    auto& def = customDefs_[i];
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    bool selected = (server.selectedParam == kCustomViewId && server.selectedCustom == i);
                    if (ImGui::Selectable((def.name + "###custom" + std::to_string(def.id)).c_str(),
                                          selected,
                                          ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowItemOverlap)) {
                        server.selectedParam = kCustomViewId;
                        server.selectedCustom = i;
                    }
                    ImGui::SetItemAllowOverlap();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextDisabled("%s", FileLabel(def.file));
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextDisabled("%s", TypeLabel(def.type));
                    ImGui::TableSetColumnIndex(3);
                    if (ImGui::SmallButton(("x##del" + std::to_string(def.id)).c_str())) {
                        pendingCustomDelete = i;
                        pendingCustomDeleteId = def.id;
                        requestDeleteOnePopup = true;
                    }
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();

        if (requestDeleteOnePopup) {
            ImGui::OpenPopup("Delete Custom Parameter?");
            requestDeleteOnePopup = false;
        }
        if (requestDeleteAllPopup) {
            ImGui::OpenPopup("Delete All Custom Parameters?");
            requestDeleteAllPopup = false;
        }

        if (ImGui::BeginPopupModal("Delete Custom Parameter?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            std::string name = "this custom parameter";
            if (pendingCustomDelete >= 0 && pendingCustomDelete < (int)customDefs_.size()) {
                if (customDefs_[pendingCustomDelete].id == pendingCustomDeleteId) {
                    name = customDefs_[pendingCustomDelete].name;
                }
            }
            ImGui::Text("Delete %s?", name.c_str());
            ImGui::Separator();
            if (ImGui::Button("Delete")) {
                if (pendingCustomDelete >= 0 &&
                    pendingCustomDelete < (int)customDefs_.size() &&
                    customDefs_[pendingCustomDelete].id == pendingCustomDeleteId) {
                    deleteCustomAt(pendingCustomDelete);
                }
                pendingCustomDelete = -1;
                pendingCustomDeleteId = 0;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                pendingCustomDelete = -1;
                pendingCustomDeleteId = 0;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("Delete All Custom Parameters?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Are you sure you want to delete ALL custom parameters?");
            ImGui::TextDisabled("This cannot be undone.");
            ImGui::Separator();
            if (ImGui::Button("Delete All")) {
                requestDeleteAllConfirmPopup = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (requestDeleteAllConfirmPopup) {
            ImGui::OpenPopup("Delete All Custom Parameters (Really)?");
            requestDeleteAllConfirmPopup = false;
            deleteAllBeeped = false;
        }

        if (ImGui::BeginPopupModal("Delete All Custom Parameters (Really)?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!deleteAllBeeped) {
                MessageBeep(MB_ICONHAND);
                deleteAllBeeped = true;
            }
            ImGui::TextUnformatted("ARE YOU REALLY SURE YOU WANT TO DELETE ALL CUSTOM PARAMETERS?");
            ImGui::TextDisabled("This will remove every custom definition and value.");
            ImGui::Separator();
            if (ImGui::Button("Yes, Delete Everything")) {
                customDefs_.clear();
                nextCustomId_ = 1;
                for (auto& s : servers_) {
                    s.customValues.clear();
                    if (s.selectedParam == kCustomViewId) s.selectedParam = -1;
                    s.selectedCustom = -1;
                }
                saveCustomSettings();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }
    ImGui::EndChild();
}

void UiApp::drawParamEditor(const ParamDef& def, ParamValue& value) {
    ImGui::Separator();

    if (def.file == ConfigFile::Params && def.cliFlag) {
        ImGui::Checkbox("Include flag", &value.enabled);
    } else {
        ImGui::Checkbox("Override value", &value.enabled);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset to default")) {
        resetToDefault(def.id, value);
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply to all servers")) {
        applyToAllServers(def.id, value);
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy line")) {
        std::string preview = BuildPreviewLine(def, value);
        ImGui::SetClipboardText(preview.c_str());
    }

    if (def.file == ConfigFile::Params && def.cliFlag) {
        ImGui::TextDisabled("Flag-only parameter. Toggle Include to enable.");
        return;
    }

    std::string defText = ValueToString(def, def.defaults);
    if (!def.units.empty()) defText += " " + def.units;
    ImGui::TextDisabled("Default: %s", defText.c_str());

    ImGui::Spacing();
    switch (def.type) {
        case ParamType::Bool: {
            bool current = value.b;
            ImGui::Checkbox("Enabled", &current);
            ImGui::SameLine();
            if (ImGui::RadioButton("On", current)) current = true;
            ImGui::SameLine();
            if (ImGui::RadioButton("Off", !current)) current = false;
            value.b = current;
            break;
        }
        case ParamType::Int: {
            int current = value.i;
            if (def.hasRange) {
                ImGui::SliderInt("##intslider", &current, (int)def.minValue, (int)def.maxValue);
            }
            ImGui::SetNextItemWidth(120.0f);
            ImGui::InputInt("Value", &current, (int)def.step);
            ImGui::SameLine();
            if (ImGui::Button("-")) current -= (int)def.step;
            ImGui::SameLine();
            if (ImGui::Button("+")) current += (int)def.step;
            if (def.hasRange) current = ClampInt(current, (int)def.minValue, (int)def.maxValue);
            value.i = current;
            if (!def.units.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", def.units.c_str());
            }
            break;
        }
        case ParamType::Float: {
            float current = value.f;
            if (def.hasRange) {
                ImGui::SliderFloat("##floatslider", &current, def.minValue, def.maxValue, "%.3f");
            }
            ImGui::SetNextItemWidth(120.0f);
            ImGui::InputFloat("Value", &current, def.step, def.step * 5.0f, "%.3f");
            ImGui::SameLine();
            if (ImGui::Button("-")) current -= def.step;
            ImGui::SameLine();
            if (ImGui::Button("+")) current += def.step;
            if (def.hasRange) current = ClampFloat(current, def.minValue, def.maxValue);
            value.f = current;
            if (!def.units.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", def.units.c_str());
            }
            break;
        }
        case ParamType::String: {
            ImGuiInputTextFlags flags = def.isPassword && !value.reveal ? ImGuiInputTextFlags_Password : 0;
            if (!def.placeholder.empty()) {
                InputTextWithHintString("Value", def.placeholder.c_str(), &value.s, flags);
            } else {
                InputTextString("Value", &value.s, flags);
            }
            if (def.isPassword) {
                ImGui::SameLine();
                ImGui::Checkbox("Show", &value.reveal);
            }
            break;
        }
        case ParamType::Enum: {
            int current = value.enumIndex;
            std::vector<const char*> items;
            items.reserve(def.enumOptions.size());
            for (const auto& opt : def.enumOptions) items.push_back(opt.c_str());
            if (!items.empty()) {
                ImGui::Combo("Value", &current, items.data(), (int)items.size());
                value.enumIndex = current;
                if (current >= 0 && current < (int)def.enumOptions.size()) {
                    if (def.enumOptions[current] == "Custom") {
                        InputTextString("Custom", &value.s);
                    } else {
                        value.s = def.enumOptions[current];
                    }
                }
            }
            break;
        }
        case ParamType::StringList: {
            ImGui::TextUnformatted("List values");
            ImGui::BeginChild("ListEditor", ImVec2(0, 140), true);
            for (size_t i = 0; i < value.list.size(); ++i) {
                ImGui::PushID((int)i);
                InputTextString("##listitem", &value.list[i]);
                ImGui::SameLine();
                if (ImGui::Button("X")) {
                    value.list.erase(value.list.begin() + (int)i);
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
            ImGui::EndChild();

            if (ImGui::Button("+ Add")) {
                value.list.push_back("");
            }
            ImGui::SameLine();
            if (ImGui::Button("Paste CSV")) {
                const char* clip = ImGui::GetClipboardText();
                if (clip && clip[0]) {
                    auto parts = SplitCsv(clip);
                    value.list.insert(value.list.end(), parts.begin(), parts.end());
                }
            }
            break;
        }
        default:
            break;
    }
}

void UiApp::drawInlineControl(const ParamDef& def, ParamValue& value) {
    ImGui::PushID(def.id);
    switch (def.type) {
        case ParamType::Bool: {
            ImGui::Checkbox("##bool", &value.b);
            break;
        }
        case ParamType::Int: {
            ImGui::SetNextItemWidth(-FLT_MIN);
            int current = value.i;
            if (ImGui::InputInt("##int", &current, (int)def.step)) {
                if (def.hasRange) current = ClampInt(current, (int)def.minValue, (int)def.maxValue);
                value.i = current;
            }
            break;
        }
        case ParamType::Float: {
            ImGui::SetNextItemWidth(-FLT_MIN);
            float current = value.f;
            if (ImGui::InputFloat("##float", &current, def.step, def.step * 5.0f, "%.3f")) {
                if (def.hasRange) current = ClampFloat(current, def.minValue, def.maxValue);
                value.f = current;
            }
            break;
        }
        case ParamType::Enum: {
            std::vector<const char*> items;
            items.reserve(def.enumOptions.size());
            for (const auto& opt : def.enumOptions) items.push_back(opt.c_str());
            int current = value.enumIndex;
            if (!items.empty()) {
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##enum", &current, items.data(), (int)items.size())) {
                    value.enumIndex = current;
                    if (current >= 0 && current < (int)def.enumOptions.size()) {
                        if (def.enumOptions[current] == "Custom") {
                            // leave value.s for custom entry
                        } else {
                            value.s = def.enumOptions[current];
                        }
                    }
                }
                if (current >= 0 && current < (int)def.enumOptions.size() && def.enumOptions[current] == "Custom") {
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    InputTextString("##custom", &value.s);
                }
            }
            break;
        }
        case ParamType::StringList: {
            auto& scratch = listScratch_[def.id];
            std::string current = JoinList(value.list, ",");
            if (scratch.empty() && !current.empty()) scratch = current;
            ImGui::SetNextItemWidth(-FLT_MIN);
            bool changed = InputTextString("##list", &scratch);
            if (changed) {
                value.list = SplitCsv(scratch);
            }
            if (!ImGui::IsItemActive() && !changed && scratch != current) {
                scratch = current;
            }
            break;
        }
        case ParamType::String:
        default: {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGuiInputTextFlags flags = def.isPassword ? ImGuiInputTextFlags_Password : 0;
            if (!def.placeholder.empty()) {
                InputTextWithHintString("##text", def.placeholder.c_str(), &value.s, flags);
            } else {
                InputTextString("##text", &value.s, flags);
            }
            break;
        }
    }
    ImGui::PopID();
}

void UiApp::openFolderPicker(int serverIndex, bool pendingInstall, int pendingAppId) {
    if (serverIndex < 0 || serverIndex >= (int)servers_.size()) return;
    folderPicker_.open = true;
    folderPicker_.targetServer = serverIndex;
    folderPicker_.pendingInstall = pendingInstall;
    folderPicker_.pendingAppId = pendingAppId;
    folderPicker_.selectedName.clear();
    folderPicker_.error.clear();
    folderPicker_.newName[0] = '\0';

    const auto& server = servers_[serverIndex];
    folderPicker_.remote = server.installViaSsh;
    folderPicker_.remoteDirty = false;
    folderPicker_.remoteDirs.clear();

    if (folderPicker_.remote) {
        std::string start = server.installDir.empty() ? "~" : server.installDir;
        folderPicker_.basePath = "/";
        folderPicker_.currentPath = start;
        folderPicker_.remoteDirty = true;
    } else {
        std::string start = server.installDir;
        if (start.empty()) {
            std::error_code ec;
            start = std::filesystem::current_path(ec).string();
        }
        if (start.empty()) start = ".";
        start = NormalizePath(start);
        if (start.empty()) start = ".";

        std::filesystem::path startPath(start);
        std::filesystem::path base = startPath.root_path();
        if (base.empty()) base = startPath;

        folderPicker_.basePath = base.string();
        folderPicker_.currentPath = startPath.string();
    }
}

void UiApp::drawFolderPickerPopup() {
    if (!folderPicker_.open) return;
    ImGui::OpenPopup("Select Install Folder");
    if (ImGui::BeginPopupModal("Select Install Folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        std::string displayPath = folderPicker_.remote
                                  ? folderPicker_.currentPath
                                  : MakeRelativeDisplayPath(folderPicker_.basePath, folderPicker_.currentPath);
        ImGui::Text("Path: %s", displayPath.c_str());

        ImGui::Separator();
        ImGui::BeginChild("FolderList", ImVec2(520, 260), true);

        if (folderPicker_.remote) {
            if (folderPicker_.targetServer < 0 || folderPicker_.targetServer >= (int)servers_.size()) {
                folderPicker_.error = "Invalid server selection.";
            } else {
                auto& server = servers_[folderPicker_.targetServer];
                if (folderPicker_.remoteDirty) {
                    std::vector<std::string> dirs;
                    std::string resolved;
                    std::string err;
                    if (LoadRemoteFolderList(server.ssh, appDataDir_, folderPicker_.currentPath,
                                             &dirs, &resolved, &err)) {
                        folderPicker_.currentPath = resolved;
                        folderPicker_.remoteDirs = std::move(dirs);
                        folderPicker_.error.clear();
                    } else {
                        folderPicker_.error = err.empty() ? "Remote list failed." : err;
                    }
                    folderPicker_.remoteDirty = false;
                }

                if (folderPicker_.currentPath != "/") {
                    if (ImGui::Selectable("..", false, ImGuiSelectableFlags_AllowDoubleClick)) {
                        folderPicker_.currentPath = RemoteJoinPath(folderPicker_.currentPath, "..");
                        folderPicker_.selectedName.clear();
                        folderPicker_.remoteDirty = true;
                    }
                }

                for (const auto& name : folderPicker_.remoteDirs) {
                    bool selected = (folderPicker_.selectedName == name);
                    if (ImGui::Selectable(name.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick)) {
                        folderPicker_.selectedName = name;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                            folderPicker_.currentPath = RemoteJoinPath(folderPicker_.currentPath, name);
                            folderPicker_.selectedName.clear();
                            folderPicker_.remoteDirty = true;
                        }
                    }
                }
            }
        } else {
            if (!IsSamePath(folderPicker_.currentPath, folderPicker_.basePath)) {
                if (ImGui::Selectable("..", false, ImGuiSelectableFlags_AllowDoubleClick)) {
                    std::filesystem::path parent = std::filesystem::path(folderPicker_.currentPath).parent_path();
                    folderPicker_.currentPath = parent.string();
                    folderPicker_.selectedName.clear();
                }
            }

            std::vector<std::string> dirs;
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(folderPicker_.currentPath, ec)) {
                if (ec) break;
                if (entry.is_directory(ec)) {
                    dirs.push_back(entry.path().filename().string());
                }
            }
            std::sort(dirs.begin(), dirs.end(), [](const std::string& a, const std::string& b) {
                return ToLower(a) < ToLower(b);
            });

            for (const auto& name : dirs) {
                bool selected = (folderPicker_.selectedName == name);
                if (ImGui::Selectable(name.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick)) {
                    folderPicker_.selectedName = name;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        std::filesystem::path next = std::filesystem::path(folderPicker_.currentPath) / name;
                        folderPicker_.currentPath = next.string();
                        folderPicker_.selectedName.clear();
                    }
                }
            }
        }

        ImGui::EndChild();

        ImGui::Separator();
        const char* selectedLabel = folderPicker_.selectedName.empty() ? "(current folder)" : folderPicker_.selectedName.c_str();
        ImGui::Text("Selected: %s", selectedLabel);

        ImGui::PushItemWidth(-1);
        ImGui::InputTextWithHint("##newfolder", "New folder name", folderPicker_.newName, sizeof(folderPicker_.newName));
        ImGui::PopItemWidth();

        if (!folderPicker_.error.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", folderPicker_.error.c_str());
        }

        if (ImGui::Button("Cancel")) {
            folderPicker_.open = false;
            folderPicker_.pendingInstall = false;
            folderPicker_.pendingAppId = 0;
            folderPicker_.error.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("mkdir")) {
            folderPicker_.error.clear();
            std::string name = Trim(folderPicker_.newName);
            if (name.empty()) {
                folderPicker_.error = "Enter a folder name.";
            } else if (name.find_first_of("\\/:") != std::string::npos) {
                folderPicker_.error = "Folder name cannot contain /, \\, or :.";
            } else {
                if (folderPicker_.remote) {
                    if (folderPicker_.targetServer < 0 || folderPicker_.targetServer >= (int)servers_.size()) {
                        folderPicker_.error = "Invalid server selection.";
                    } else {
                        auto& server = servers_[folderPicker_.targetServer];
                        std::string newPath = RemoteJoinPath(folderPicker_.currentPath, name);
                        std::string err;
                        if (!RemoteMkdir(server.ssh, appDataDir_, newPath, &err)) {
                            folderPicker_.error = err.empty() ? "mkdir failed." : err;
                        } else {
                            folderPicker_.selectedName = name;
                            folderPicker_.newName[0] = '\0';
                            folderPicker_.remoteDirty = true;
                        }
                    }
                } else {
                    std::filesystem::path newPath = std::filesystem::path(folderPicker_.currentPath) / name;
                    std::error_code mec;
                    if (!std::filesystem::create_directory(newPath, mec)) {
                        folderPicker_.error = mec ? mec.message() : "Folder already exists.";
                    } else {
                        folderPicker_.selectedName = name;
                        folderPicker_.newName[0] = '\0';
                    }
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("OK")) {
            folderPicker_.error.clear();
            if (folderPicker_.remote) {
                std::string chosen = folderPicker_.currentPath;
                if (!folderPicker_.selectedName.empty()) {
                    chosen = RemoteJoinPath(chosen, folderPicker_.selectedName);
                }
                chosen = NormalizeRemotePath(chosen);
                if (chosen.empty()) {
                    folderPicker_.error = "Choose a folder.";
                } else {
                    if (folderPicker_.targetServer >= 0 && folderPicker_.targetServer < (int)servers_.size()) {
                        servers_[folderPicker_.targetServer].installDir = chosen;
                    }
                    folderPicker_.open = false;
                    folderPicker_.pendingInstall = false;
                    folderPicker_.pendingAppId = 0;
                    ImGui::CloseCurrentPopup();
                }
            } else {
                std::filesystem::path chosen = folderPicker_.currentPath;
                if (!folderPicker_.selectedName.empty()) {
                    chosen /= folderPicker_.selectedName;
                }
                std::string chosenText = NormalizePath(chosen.string());
                if (chosenText.empty() || IsSamePath(chosenText, folderPicker_.basePath)) {
                    folderPicker_.error = "Choose a folder below the base path.";
                } else {
                    if (folderPicker_.targetServer >= 0 && folderPicker_.targetServer < (int)servers_.size()) {
                        servers_[folderPicker_.targetServer].installDir = chosenText;
                        if (folderPicker_.pendingInstall && folderPicker_.pendingAppId > 0 && windowHandle_) {
                        bool usePreaquatica = servers_[folderPicker_.targetServer].usePreaquatica &&
                                              (servers_[folderPicker_.targetServer].flavor == GameFlavor::Evolved);
                        LaunchSteamCmdInstall(reinterpret_cast<HWND>(windowHandle_), chosenText, folderPicker_.pendingAppId, usePreaquatica);
                        }
                    }
                    folderPicker_.open = false;
                    folderPicker_.pendingInstall = false;
                    folderPicker_.pendingAppId = 0;
                    ImGui::CloseCurrentPopup();
                }
            }
        }

        ImGui::EndPopup();
    }
}

void UiApp::drawAllView(ServerProfile& server) {
    ImGui::TextUnformatted("All Settings");
    ImGui::Separator();
    ImGui::InputTextWithHint("##allSearch", "Search all settings...", allViewSearch_, sizeof(allViewSearch_));

    ImGui::Spacing();
    ImGui::TextUnformatted("Filters");
    if (ImGui::Selectable("All", allViewFileFilter_ == ConfigFile::All, 0, ImVec2(40, 0))) allViewFileFilter_ = ConfigFile::All;
    ImGui::SameLine();
    if (ImGui::Selectable("Params", allViewFileFilter_ == ConfigFile::Params, 0, ImVec2(60, 0))) allViewFileFilter_ = ConfigFile::Params;
    ImGui::SameLine();
    if (ImGui::Selectable("GUS", allViewFileFilter_ == ConfigFile::GameUserSettings, 0, ImVec2(50, 0))) allViewFileFilter_ = ConfigFile::GameUserSettings;
    ImGui::SameLine();
    if (ImGui::Selectable("Game.ini", allViewFileFilter_ == ConfigFile::GameIni, 0, ImVec2(70, 0))) allViewFileFilter_ = ConfigFile::GameIni;

    ImGui::SameLine();
    ImGui::Checkbox("Only enabled", &allViewOnlyEnabled_);
    ImGui::SameLine();
    ImGui::Checkbox("Show advanced", &allViewShowAdvanced_);
    ImGui::SameLine();
    ImGui::Checkbox("ASA##allview", &allViewShowASA_);
    ImGui::SameLine();
    ImGui::Checkbox("ASE##allview", &allViewShowASE_);

    auto categories = buildCategories(allViewFileFilter_);
    if (std::find(categories.begin(), categories.end(), allViewCategoryFilter_) == categories.end()) {
        allViewCategoryFilter_ = "All";
    }
    if (ImGui::BeginCombo("Category", allViewCategoryFilter_.empty() ? "All" : allViewCategoryFilter_.c_str())) {
        for (const auto& cat : categories) {
            bool selected = (allViewCategoryFilter_ == cat || (allViewCategoryFilter_.empty() && cat == "All"));
            if (ImGui::Selectable(cat.c_str(), selected)) {
                allViewCategoryFilter_ = cat;
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImGui::Separator();

    std::vector<int> filtered;
    std::string filterText = allViewSearch_;
    for (size_t i = 0; i < defs_.size(); ++i) {
        auto& def = defs_[i];
        auto& val = server.values[i];
        if (allViewFileFilter_ != ConfigFile::All && def.file != allViewFileFilter_) continue;
        if (!allViewCategoryFilter_.empty() && allViewCategoryFilter_ != "All" && def.category != allViewCategoryFilter_) continue;
        if (!allViewShowAdvanced_ && def.advanced) continue;
        if (allViewOnlyEnabled_ && !val.enabled) continue;
        if (!passesPlatformFilter(def, allViewShowASA_, allViewShowASE_)) continue;
        if (!filterText.empty()) {
            bool match = ContainsCaseInsensitive(def.name, filterText) ||
                         ContainsCaseInsensitive(def.key, filterText) ||
                         ContainsCaseInsensitive(def.category, filterText);
            if (!match) {
                const std::string& doc = loadDocText(def.descPath);
                match = ContainsCaseInsensitive(doc, filterText);
            }
            if (!match) continue;
        }
        filtered.push_back((int)i);
    }

    ImGui::Text("Showing %d settings", (int)filtered.size());
    ImGui::Separator();

    ImGui::BeginChild("AllViewScroll", ImVec2(0, 0), true);
    for (int idx : filtered) {
        auto& def = defs_[idx];
        auto& val = server.values[idx];
        ImGui::PushID(def.id);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen;
        std::string header = def.name + "###card";
        if (ImGui::CollapsingHeader(header.c_str(), flags)) {
            ImGui::TextDisabled("%s  |  %s", FileLabel(def.file), def.category.c_str());
            ImGui::TextDisabled("%s", def.key.c_str());
            drawParamEditor(def, val);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Preview");
            std::string preview = BuildPreviewLine(def, val);
            ImGui::BeginChild("PreviewBoxAll", ImVec2(0, 50), true);
            ImGui::TextWrapped("%s", preview.c_str());
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Documentation");
            ImGui::BeginChild("DocBoxAll", ImVec2(0, 120), true);
            const std::string& doc = loadDocText(def.descPath);
            ImGui::TextWrapped("%s", doc.c_str());
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Notes");
            InputTextMultilineString("##notesAll", &val.notes, ImVec2(0, 70));
        }
        ImGui::PopID();
        ImGui::Spacing();
    }
    ImGui::EndChild();
}

void UiApp::drawFilesView(ServerProfile& server) {
    ImGui::TextUnformatted("Files");
    ImGui::TextDisabled("Paste or edit the full file content. Changes sync automatically.");
    ImGui::Separator();

    auto parseIntoSettings = [&](const std::string& text,
                                 ConfigFile file,
                                 int& known,
                                 int& unknown,
                                 std::vector<std::string>& invalidLines) {
        for (size_t i = 0; i < defs_.size(); ++i) {
            if (defs_[i].file != file) continue;
            server.values[i] = defs_[i].defaults;
            server.values[i].enabled = false;
        }
        for (size_t i = 0; i < customDefs_.size(); ++i) {
            if (customDefs_[i].file != file) continue;
            ensureCustomValues(server);
            server.customValues[i] = customDefs_[i].defaults;
            server.customValues[i].enabled = false;
        }
        std::unordered_map<std::string, std::string> parsed =
            (file == ConfigFile::Params)
                ? ParseParamsTextWithErrors(text, invalidLines)
                : ParseIniTextWithErrors(text, invalidLines);
        known = 0;
        unknown = 0;

        for (const auto& kv : parsed) {
            bool matched = false;
            for (size_t i = 0; i < defs_.size(); ++i) {
                auto& def = defs_[i];
                if (def.file != file) continue;
                std::string key = def.key;
                if (!key.empty() && (key[0] == '-' || key[0] == '?')) key.erase(0, 1);
                if (ToLower(key) != kv.first) continue;
                if (def.cliFlag && file == ConfigFile::Params) {
                    server.values[i].enabled = true;
                    server.values[i].b = true;
                    matched = true;
                } else {
                    ParamValue v = server.values[i];
                    if (ParseValueInto(def.type, def.enumOptions, kv.second, v)) {
                        v.enabled = true;
                        server.values[i] = v;
                        matched = true;
                    }
                }
            }
            for (size_t i = 0; i < customDefs_.size(); ++i) {
                auto& def = customDefs_[i];
                if (def.file != file) continue;
                std::string key = def.key;
                if (!key.empty() && (key[0] == '-' || key[0] == '?')) key.erase(0, 1);
                if (ToLower(key) != kv.first) continue;
                ensureCustomValues(server);
                ParamValue v = server.customValues[i];
                if (ParseValueInto(def.type, def.enumOptions, kv.second, v)) {
                    v.enabled = true;
                    server.customValues[i] = v;
                    matched = true;
                }
            }
            if (matched) known++;
            else unknown++;
        }
    };

    ensureCustomValues(server);
    std::string desiredParams = BuildFileText(server, defs_, customDefs_, ConfigFile::Params);
    std::string desiredGus = BuildFileText(server, defs_, customDefs_, ConfigFile::GameUserSettings);
    std::string desiredGameIni = BuildFileText(server, defs_, customDefs_, ConfigFile::GameIni);

    ImGui::BeginChild("FilesScroll", ImVec2(0, 0), false);

    ImGui::TextUnformatted("params.txt");
    ImGui::Checkbox("Read-only##params", &server.files.includeParams);
    ImGuiInputTextFlags paramsFlags = server.files.includeParams ? ImGuiInputTextFlags_ReadOnly : 0;
    bool paramsChanged = InputTextMultilineString("##params_text", &server.files.paramsText, ImVec2(0, 140), paramsFlags);
    bool paramsActive = ImGui::IsItemActive();
    if (paramsChanged) {
        parseIntoSettings(server.files.paramsText, ConfigFile::Params,
                          server.files.paramsKnown, server.files.paramsUnknown,
                          server.files.paramsInvalid);
    }
    if (!paramsActive && server.files.paramsText != desiredParams) {
        server.files.paramsText = desiredParams;
    }

    ImGui::Spacing();
    ImGui::Separator();

    ImGui::TextUnformatted("GameUserSettings.ini");
    ImGui::Checkbox("Read-only##gus", &server.files.includeGus);
    ImGuiInputTextFlags gusFlags = server.files.includeGus ? ImGuiInputTextFlags_ReadOnly : 0;
    bool gusChanged = InputTextMultilineString("##gus_text", &server.files.gusText, ImVec2(0, 160), gusFlags);
    bool gusActive = ImGui::IsItemActive();
    if (gusChanged) {
        parseIntoSettings(server.files.gusText, ConfigFile::GameUserSettings,
                          server.files.gusKnown, server.files.gusUnknown,
                          server.files.gusInvalid);
    }
    if (!gusActive && server.files.gusText != desiredGus) {
        server.files.gusText = desiredGus;
    }

    ImGui::Spacing();
    ImGui::Separator();

    ImGui::TextUnformatted("Game.ini");
    ImGui::Checkbox("Read-only##gameini", &server.files.includeGameIni);
    ImGuiInputTextFlags gameIniFlags = server.files.includeGameIni ? ImGuiInputTextFlags_ReadOnly : 0;
    bool gameIniChanged = InputTextMultilineString("##gameini_text", &server.files.gameIniText, ImVec2(0, 160), gameIniFlags);
    bool gameIniActive = ImGui::IsItemActive();
    if (gameIniChanged) {
        parseIntoSettings(server.files.gameIniText, ConfigFile::GameIni,
                          server.files.gameIniKnown, server.files.gameIniUnknown,
                          server.files.gameIniInvalid);
    }
    if (!gameIniActive && server.files.gameIniText != desiredGameIni) {
        server.files.gameIniText = desiredGameIni;
    }

    ImGui::EndChild();
}

void UiApp::drawSshView(ServerProfile& server) {
    ImGui::TextUnformatted("Remote Terminal");
    ImGui::TextDisabled("Clean SSH workflow with an embedded terminal.");
    ImGui::Separator();

    if (!sshSession_.active && sshSession_.session) {
        stopSshSession();
    }

    bool canConnect = !server.ssh.host.empty() && !server.ssh.user.empty();
    bool connected = sshSession_.active;
    ImVec4 statusColor = connected ? ImVec4(0.35f, 0.85f, 0.45f, 1.0f) : ImVec4(0.90f, 0.45f, 0.45f, 1.0f);
    const char* statusText = connected ? "Connected" : "Disconnected";

    ImGui::BeginChild("SshControls", ImVec2(0, 160), true);
    ImGui::TextUnformatted("Connection");
    ImGui::SameLine();
    ImGui::TextColored(statusColor, "%s", statusText);
    ImGui::Separator();

    if (ImGui::BeginTable("SshQuick", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Port", ImGuiTableColumnFlags_WidthFixed, 80.0f);
        ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 240.0f);
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        InputTextWithHintString("##ssh_host", "example.com", &server.ssh.host);

        ImGui::TableSetColumnIndex(1);
        InputTextWithHintString("##ssh_port", "22", &server.ssh.port);

        ImGui::TableSetColumnIndex(2);
        InputTextWithHintString("##ssh_user", "arkadmin", &server.ssh.user);

        ImGui::TableSetColumnIndex(3);
        if (!connected) {
            if (!canConnect) ImGui::BeginDisabled();
            if (ImGui::Button("Connect")) {
                if (!startSshSession(activeServer_, server.ssh)) {
                    std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
                    sshSession_.output.append("Failed to start SSH session. Check host/user and credentials.\n");
                    sshSession_.hasNewOutput = true;
                    sshSession_.displayDirty = true;
                }
            }
            if (!canConnect) ImGui::EndDisabled();
        } else {
            if (ImGui::Button("Disconnect")) {
                stopSshSession();
            }
        }

        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::Checkbox("Use key", &server.ssh.useKey);
    ImGui::SameLine();
    ImGui::Checkbox("Auto-send stored password", &server.ssh.autoSendPassword);
    ImGui::SameLine();
    if (ImGui::Button("Password...")) {
        ImGui::OpenPopup("Store SSH Password");
    }

    if (server.ssh.useKey) {
        ImGui::SetNextItemWidth(-1);
        InputTextWithHintString("##ssh_keypath", "C:\\Users\\You\\.ssh\\id_rsa", &server.ssh.keyPath);
    }

    if (ImGui::BeginPopupModal("Store SSH Password", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        std::string credTarget = BuildSshCredentialTarget(server.ssh);
        bool canManageCreds = !credTarget.empty();
        static char passwordBuf[256] = "";
        ImGui::TextUnformatted("Save password for this host/user.");
        ImGui::InputText("Password", passwordBuf, sizeof(passwordBuf), ImGuiInputTextFlags_Password);
        ImGui::Separator();
        if (ImGui::Button("Save")) {
            if (canManageCreds) {
                WriteCredential(credTarget, server.ssh.user, passwordBuf);
            }
            passwordBuf[0] = '\0';
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Forget")) {
            if (canManageCreds) {
                DeleteCredential(credTarget);
            }
            passwordBuf[0] = '\0';
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            passwordBuf[0] = '\0';
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::CollapsingHeader("Advanced", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Host keys: accept-new (stored locally).");
        ImGui::Checkbox("Verbose logs", &server.ssh.verbose);
        ImGui::SameLine();
        ImGui::Checkbox("Password-only auth", &server.ssh.passwordOnly);

        ImGui::SetNextItemWidth(140.0f);
        ImGui::InputInt("Connect timeout", &server.ssh.connectTimeout);
        if (server.ssh.connectTimeout < 0) server.ssh.connectTimeout = 0;
        ImGui::SameLine();
        ImGui::TextDisabled("s");
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Known hosts: %s", (appDataDir_ + "\\known_hosts").c_str());

    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::BeginChild("SshSession", ImVec2(0, 0), true);
    ImGui::TextUnformatted("Terminal");
    ImGui::SameLine();
    ImGui::TextColored(statusColor, "%s", statusText);
    if (connected && !server.ssh.user.empty() && !server.ssh.host.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s@%s", server.ssh.user.c_str(), server.ssh.host.c_str());
        if (!server.ssh.port.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled(":%s", server.ssh.port.c_str());
        }
        ImGui::SameLine();
        ImGui::TextDisabled(sshSession_.usedPty ? "[PTY]" : "[SSH]");
    }

    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) {
        std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
        sshSession_.output.clear();
        sshSession_.display.clear();
        sshSession_.displayDirty = false;
        sshTerminal_.reset();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &sshSession_.autoScroll);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Quick Commands");
    ImGui::BeginDisabled(!sshSession_.active);
    if (ImGui::SmallButton("RAM")) {
        sendSshLine("free -h");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Disk")) {
        sendSshLine("df -h");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Uptime")) {
        sendSshLine("uptime");
    }
    ImGui::EndDisabled();

    if (sshSession_.active && !sshSession_.receivedData && !sshSession_.hintShown) {
        if (GetTickCount64() - sshSession_.startTick > 3000) {
            std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
            if (sshSession_.usedPty) {
                sshSession_.output.append("No output yet. If this hangs, check host/port or credentials.\n");
            } else {
                sshSession_.output.append("No output yet. PTY not granted; some prompts may not appear.\n");
            }
            sshSession_.hasNewOutput = true;
            sshSession_.displayDirty = true;
            sshSession_.hintShown = true;
        }
    }

    if (sshSession_.active && sshSession_.awaitingPassword) {
        ImGui::Spacing();
        bool autoSendOn = server.ssh.autoSendPassword && CredentialExists(BuildSshCredentialTarget(server.ssh));
        if (autoSendOn) {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.6f, 1.0f), "SSH is waiting for a password (auto-send on).");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.6f, 1.0f), "SSH is waiting for a password (auto-send off).");
        }
    }

    ImGui::Spacing();
    ImGui::TextDisabled(sshSession_.terminalFocused ? "Terminal focused (click outside to release)." : "Click inside the terminal to focus.");

    std::string pending;
    {
        std::lock_guard<std::mutex> lock(sshSession_.outputMutex);
        pending.swap(sshSession_.output);
    }
    if (!pending.empty()) {
        DebugLogBytes("recv", pending.data(), pending.size());
        sshTerminal_.write(pending.c_str(), (int)pending.size());
    }

    ImGui::BeginChild("SshTerminal", ImVec2(0, 0), true, ImGuiWindowFlags_NoNav);
    bool terminalHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (terminalHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        sshSession_.terminalFocused = true;
    }
    if (!terminalHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        sshSession_.terminalFocused = false;
    }

    sshTerminal_.setEmbedded(false);
    sshTerminal_.setVisible(true);
    sshTerminal_.setInputEnabled(sshSession_.active);
    sshTerminal_.setFocused(sshSession_.terminalFocused && sshSession_.active);
    sshTerminal_.render();

    bool terminalFocused = sshSession_.terminalFocused && sshSession_.active;
    sshSession_.editingOutput = terminalFocused;
    if (sshSession_.autoScroll && sshSession_.hasNewOutput && !sshSession_.editingOutput) {
        sshTerminal_.scrollToBottom();
        sshSession_.hasNewOutput = false;
    }
    ImGui::EndChild();

    char inputBuf[256];
    while (true) {
        int readCount = sshTerminal_.read(inputBuf, (int)sizeof(inputBuf));
        if (readCount <= 0) break;
        std::string typed(inputBuf, inputBuf + readCount);
        sendSshRaw(typed);
    }

    ImGui::EndChild();
}

void UiApp::drawDashboardView(ServerProfile& server) {
    ImGui::TextUnformatted("Dashboard");
    ImGui::TextDisabled("Live system metrics pulled over SSH.");
    ImGui::Separator();

    bool sshConfigured = server.installViaSsh && !server.ssh.host.empty() && !server.ssh.user.empty();
    if (!sshConfigured) {
        stopDashboardSession(false);
        ImGui::TextDisabled("Configure SSH host/user and enable SSH install to use the dashboard.");
        ImGui::TextDisabled("Tip: Set host/user in the Remote Terminal tab.");
        return;
    }

    bool manualStop = false;
    {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        manualStop = dashboard_.manualStop;
    }
    if ((!dashboard_.running || dashboard_.serverIndex != activeServer_) && !manualStop) {
        startDashboardSession(server);
    }

    bool running = dashboard_.running;
    if (!running) {
        if (ImGui::Button("Start")) {
            startDashboardSession(server);
        }
    } else {
        if (ImGui::Button("Restart")) {
            startDashboardSession(server);
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop")) {
            stopDashboardSession(true);
        }
    }

    struct Snapshot {
        std::string status;
        bool connected = false;
        std::string diskDevice;
        std::string mountPath;
        float cpu = 0.0f;
        float ram = 0.0f;
        float diskUsage = 0.0f;
        float diskRead = 0.0f;
        float diskWrite = 0.0f;
        float freeGb = 0.0f;
        std::vector<float> cpuHist;
        std::vector<float> ramHist;
        std::vector<float> diskUsageHist;
        std::vector<float> diskReadHist;
        std::vector<float> diskWriteHist;
        std::vector<float> freeGbHist;
    } snap;

    {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        snap.status = dashboard_.status;
        snap.connected = dashboard_.connected;
        snap.diskDevice = dashboard_.diskDevice;
        snap.mountPath = dashboard_.mountPath;
        snap.cpu = dashboard_.lastCpu;
        snap.ram = dashboard_.lastRam;
        snap.diskUsage = dashboard_.lastDiskUsage;
        snap.diskRead = dashboard_.lastDiskRead;
        snap.diskWrite = dashboard_.lastDiskWrite;
        snap.freeGb = dashboard_.lastFreeGb;
        snap.cpuHist = dashboard_.cpuHistory;
        snap.ramHist = dashboard_.ramHistory;
        snap.diskUsageHist = dashboard_.diskUsageHistory;
        snap.diskReadHist = dashboard_.diskReadHistory;
        snap.diskWriteHist = dashboard_.diskWriteHistory;
        snap.freeGbHist = dashboard_.freeGbHistory;
    }

    ImGui::SameLine();
    ImGui::TextDisabled("Status: %s", snap.status.empty() ? "Idle" : snap.status.c_str());

    ImGui::Spacing();
    ImGui::BeginChild("DashboardSummary", ImVec2(0, 120), true);
    ImGui::TextUnformatted("Current");
    ImGui::Separator();
    if (ImGui::BeginTable("DashSummaryTable", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Text("CPU: %.1f%%", snap.cpu);
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("RAM: %.1f%%", snap.ram);
        ImGui::TableSetColumnIndex(2);
        ImGui::Text("Disk Used: %.1f%%", snap.diskUsage);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Text("Disk Read: %.2f MB/s", snap.diskRead);
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("Disk Write: %.2f MB/s", snap.diskWrite);
        ImGui::TableSetColumnIndex(2);
        ImGui::Text("Free Space: %.2f GB", snap.freeGb);
        ImGui::EndTable();
    }
    if (!snap.mountPath.empty()) {
        ImGui::TextDisabled("Mount: %s", snap.mountPath.c_str());
    }
    if (!snap.diskDevice.empty()) {
        ImGui::TextDisabled("Disk: %s", snap.diskDevice.c_str());
    }
    ImGui::EndChild();

    ImGui::Spacing();

    auto plotSeries = [](const char* title,
                         const char* id,
                         const std::vector<float>& values,
                         float minVal,
                         float maxVal) {
        ImGui::TextUnformatted(title);
        if (values.empty()) {
            ImGui::Dummy(ImVec2(0, 80));
            return;
        }
        if (maxVal <= minVal) maxVal = minVal + 1.0f;
        ImGui::PlotLines(id, values.data(), (int)values.size(), 0, nullptr, minVal, maxVal, ImVec2(0, 80));
    };

    auto maxIn = [](const std::vector<float>& values) {
        float maxVal = 1.0f;
        for (float v : values) {
            if (v > maxVal) maxVal = v;
        }
        return maxVal;
    };

    if (ImGui::BeginTable("DashGraphs", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        plotSeries("CPU Usage %", "##cpu_plot", snap.cpuHist, 0.0f, 100.0f);
        ImGui::TableSetColumnIndex(1);
        plotSeries("RAM Usage %", "##ram_plot", snap.ramHist, 0.0f, 100.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        plotSeries("Disk Usage %", "##disk_usage_plot", snap.diskUsageHist, 0.0f, 100.0f);
        ImGui::TableSetColumnIndex(1);
        plotSeries("Free Space (GB)", "##free_gb_plot", snap.freeGbHist, 0.0f, maxIn(snap.freeGbHist));

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        plotSeries("Disk Read (MB/s)", "##disk_read_plot", snap.diskReadHist, 0.0f, maxIn(snap.diskReadHist));
        ImGui::TableSetColumnIndex(1);
        plotSeries("Disk Write (MB/s)", "##disk_write_plot", snap.diskWriteHist, 0.0f, maxIn(snap.diskWriteHist));
        ImGui::EndTable();
    }
}

void UiApp::drawCustomDetail(ServerProfile& server) {
    ensureCustomValues(server);
    if (server.selectedCustom < 0 || server.selectedCustom >= (int)customDefs_.size()) {
        ImGui::TextDisabled("Select a custom setting from the left panel.");
        return;
    }

    CustomDef& def = customDefs_[server.selectedCustom];
    ParamValue& value = server.customValues[server.selectedCustom];
    bool changed = false;

    ImGui::TextUnformatted("Custom Parameter");
    ImGui::Separator();

    ImGui::PushItemWidth(-1);
    changed |= InputTextString("Name", &def.name);
    changed |= InputTextString("Key", &def.key);
    ImGui::PopItemWidth();

    const char* fileLabel = FileLabel(def.file);
    if (ImGui::BeginCombo("File", fileLabel)) {
        if (ImGui::Selectable("params.txt", def.file == ConfigFile::Params)) { def.file = ConfigFile::Params; changed = true; }
        if (ImGui::Selectable("GameUserSettings.ini", def.file == ConfigFile::GameUserSettings)) { def.file = ConfigFile::GameUserSettings; changed = true; }
        if (ImGui::Selectable("Game.ini", def.file == ConfigFile::GameIni)) { def.file = ConfigFile::GameIni; changed = true; }
        ImGui::EndCombo();
    }

    const char* typeLabel = TypeLabel(def.type);
    if (ImGui::BeginCombo("Type", typeLabel)) {
        if (ImGui::Selectable("Bool", def.type == ParamType::Bool)) { def.type = ParamType::Bool; changed = true; }
        if (ImGui::Selectable("Int", def.type == ParamType::Int)) { def.type = ParamType::Int; changed = true; }
        if (ImGui::Selectable("Float", def.type == ParamType::Float)) { def.type = ParamType::Float; changed = true; }
        if (ImGui::Selectable("Text", def.type == ParamType::String)) { def.type = ParamType::String; changed = true; }
        if (ImGui::Selectable("Enum", def.type == ParamType::Enum)) { def.type = ParamType::Enum; changed = true; }
        if (ImGui::Selectable("List", def.type == ParamType::StringList)) { def.type = ParamType::StringList; changed = true; }
        ImGui::EndCombo();
    }

    changed |= InputTextString("Category", &def.category);
    changed |= InputTextMultilineString("Description", &def.description, ImVec2(0, 90));

    if (def.type == ParamType::Enum) {
        std::string options = JoinList(def.enumOptions, ",");
        if (InputTextString("Enum options (CSV)", &options)) {
            def.enumOptions = SplitCsv(options);
            changed = true;
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Default");
    ParamValue defaults = def.defaults;
    if (def.type == ParamType::Bool) {
        bool v = defaults.b;
        if (ImGui::Checkbox("##defbool", &v)) { defaults.b = v; changed = true; }
    } else if (def.type == ParamType::Int) {
        int v = defaults.i;
        if (ImGui::InputInt("##defint", &v)) { defaults.i = v; changed = true; }
    } else if (def.type == ParamType::Float) {
        float v = defaults.f;
        if (ImGui::InputFloat("##deffloat", &v)) { defaults.f = v; changed = true; }
    } else if (def.type == ParamType::String || def.type == ParamType::Enum) {
        std::string v = defaults.s;
        if (InputTextString("##defstring", &v)) { defaults.s = v; changed = true; }
    } else if (def.type == ParamType::StringList) {
        std::string v = JoinList(defaults.list, ",");
        if (InputTextString("##deflist", &v)) { defaults.list = SplitCsv(v); changed = true; }
    }
    def.defaults = defaults;

    ImGui::Separator();
    ImGui::TextUnformatted("Value");
    if (ImGui::Checkbox("Override value", &value.enabled)) {}
    ImGui::SameLine();
    if (ImGui::Button("Reset to default")) {
        resetCustomToDefault(def, value);
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply to all servers")) {
        applyCustomToAllServers(server.selectedCustom, value);
    }

    if (def.type == ParamType::Bool) {
        bool v = value.b;
        ImGui::Checkbox("Enabled", &v);
        ImGui::SameLine();
        if (ImGui::RadioButton("On", v)) v = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Off", !v)) v = false;
        value.b = v;
    } else if (def.type == ParamType::Int) {
        int v = value.i;
        ImGui::InputInt("Value", &v);
        value.i = v;
    } else if (def.type == ParamType::Float) {
        float v = value.f;
        ImGui::InputFloat("Value", &v);
        value.f = v;
    } else if (def.type == ParamType::String || def.type == ParamType::Enum) {
        InputTextString("Value", &value.s);
    } else if (def.type == ParamType::StringList) {
        std::string list = JoinList(value.list, ",");
        if (InputTextString("Value (CSV)", &list)) {
            value.list = SplitCsv(list);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Preview");
    std::string preview = BuildPreviewLine(def, value);
    ImGui::BeginChild("CustomPreview", ImVec2(0, 50), true);
    ImGui::TextWrapped("%s", preview.c_str());
    ImGui::EndChild();

    if (changed) {
        saveCustomSettings();
    }
}

void UiApp::drawDetailPanel(ServerProfile& server) {
    ImGui::BeginChild("DetailPanel", ImVec2(0, 0), true);
    if (dashboard_.running && dashboard_.serverIndex != activeServer_) {
        stopDashboardSession(false);
    }
    if (server.selectedParam == kAllViewId) {
        drawAllView(server);
        ImGui::EndChild();
        return;
    }
    if (server.selectedParam == kFilesViewId) {
        drawFilesView(server);
        ImGui::EndChild();
        return;
    }
    if (server.selectedParam == kDashboardViewId) {
        drawDashboardView(server);
        ImGui::EndChild();
        return;
    }
    if (server.selectedParam == kSshViewId) {
        drawSshView(server);
        ImGui::EndChild();
        return;
    }
    if (server.selectedParam == kCustomViewId) {
        drawCustomDetail(server);
        ImGui::EndChild();
        return;
    }
    if (server.selectedParam < 0 || server.selectedParam >= (int)defs_.size()) {
        ImGui::TextDisabled("Select a parameter from the left panel.");
        ImGui::EndChild();
        return;
    }

    ParamDef& def = defs_[server.selectedParam];
    ParamValue& value = server.values[server.selectedParam];

    ImGui::TextUnformatted(def.name.c_str());
    ImGui::TextDisabled("%s  |  %s", FileLabel(def.file), def.category.c_str());
    ImGui::TextDisabled("%s", def.key.c_str());

    drawParamEditor(def, value);

    ImGui::TextUnformatted("Preview");
    std::string preview = BuildPreviewLine(def, value);
    ImGui::BeginChild("PreviewBox", ImVec2(0, 50), true);
    ImGui::TextWrapped("%s", preview.c_str());
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Documentation");
    ImGui::BeginChild("DocBox", ImVec2(0, 180), true);
    const std::string& doc = loadDocText(def.descPath);
    ImGui::TextWrapped("%s", doc.c_str());
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Notes");
    InputTextMultilineString("##notes", &value.notes, ImVec2(0, 90));
    ImGui::EndChild();
}

void UiApp::drawServerWorkspace(ServerProfile& server) {
    bool autoDash = server.installViaSsh &&
                    server.ssh.autoConnectOnStart &&
                    !server.ssh.host.empty() &&
                    !server.ssh.user.empty();
    bool manualStop = false;
    {
        std::lock_guard<std::mutex> lock(dashboard_.mutex);
        manualStop = dashboard_.manualStop;
    }
    if (autoDash && !manualStop &&
        (!dashboard_.running || dashboard_.serverIndex != activeServer_)) {
        startDashboardSession(server);
    }

    auto filtered = buildFilteredList(server);
    ImGui::Columns(2, nullptr, false);
    float totalWidth = ImGui::GetContentRegionAvail().x;
    float minLeft = 560.0f;
    float maxLeft = totalWidth - 220.0f;
    if (maxLeft < minLeft) maxLeft = minLeft;

    float longestLabel = 0.0f;
    for (int idx : filtered) {
        const auto& def = defs_[idx];
        std::string label = def.name;
        if (fileFilter_ == ConfigFile::All) {
            label += " [" + std::string(FileLabel(def.file)) + "]";
        }
        float w = ImGui::CalcTextSize(label.c_str()).x;
        if (w > longestLabel) longestLabel = w;
    }
    float desiredLeft = longestLabel + 240.0f;
    float leftWidth = std::clamp(std::max(totalWidth * 0.58f, desiredLeft), minLeft, maxLeft);
    ImGui::SetColumnWidth(0, leftWidth);
    drawNavPanel(server, filtered);
    ImGui::NextColumn();
    drawDetailPanel(server);
    ImGui::Columns(1);
}

void UiApp::render() {
    if (defs_.empty()) return;
    drawTopBar();
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
    ImGui::Begin("ARK Server Manager", nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    drawServerTabs();
    drawFolderPickerPopup();
    saveProfilesIfNeeded();
    ImGui::End();
}

UiApp MakeDemoUiApp() {
    return UiApp();
}









