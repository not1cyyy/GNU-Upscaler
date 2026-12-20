#include "pch.h"
#include <cctype>
#include <string_view>
#include <misc/FrameStats.h>
#include "menu_common.h"
#include "gnu_ui/GnuUi.h"
#include "input/ToggleGate.h"
#include "input/KeyPressLatch.h"
#include "PresentRateMeter.h"
#include <inputs/FG/XeFG_Inputs_Dx12.h>
#include <misc/FrameLimit.h>
#include <misc/GaqController.h>

#include "input/input_system.h"

#include "font/Hack_Compressed.h"

#include <proxies/XeSS_Proxy.h>
#include <proxies/XeFG_Proxy.h>
#include <proxies/FfxApi_Proxy.h>
#include <upscalers/ffx/FFXFeature.h>
#include <fsr4/FSR4Models.h>
#include <fsr4/FSR4Presets.h>
#include <fsr4/FSR4DriverProviderVk.h>
#include <proxies/Streamline_Proxy.h>

#include <framegen/nvngx/Nvngx_FG.h>
#include <framegen/meter/FGMeter.h>
#include <framegen/reprojection/Reprojection_Dx12.h>
#include <shaders/reproject/mouseInputs/InputCollection.h>
#include <shaders/neural_look/NL_Model.h>

#include <nvapi/fakenvapi.h>
#include <hooks/Reflex_Hooks.h>
#include <hooks/Vulkan_Hooks.h>

#include <BuildInfo.h>
#include <version_check.h>

#include <imgui/imgui_internal.h>
#include <imgui/ImGuiNotify.hpp>
#include <imgui/imgui_impl_win32.h>
#include <imgui/imgui_impl_uwp.h>

#include <mutex>
#include <cstdarg>
#include <sstream>

#include <array>
#include <numeric>
#include <chrono>
#include <memory>
#include <type_traits>
#include <misc/IdentifyGpu.h>
#include <hooks/Amdxc64_Hooks.h>
#include <low_latency/input/input_common.h>
#include <plugins/PluginApi.h>
#include <hooks/Vulkan_Hooks.h>
#include <low_latency/input/input_xell.h>

enum class UiTargetMode
{
    SDR,
    LinearHDR,
    ScRGB,
    PQ,
    HLG
};

#define MARK_ALL_BACKENDS_CHANGED()                                                                                    \
    for (auto& singleChangeBackend : State::Instance().changeBackend)                                                  \
        singleChangeBackend.second = true;

static float fontSize = 14.0f; // just changing this doesn't make other elements scale ideally
static ImVec2 overlaySize(0.0f, 0.0f);
static ImVec2 overlayPosition(-1000.0f, -1000.0f);
static bool _hdrTonemapApplied = false;
static ImVec4 SdrColors[ImGuiCol_COUNT];

static bool inputMenu = false;
static bool inputFG = false;
static bool fgHotkeyLeftDefault = false; // FG hotkey temporarily overrode Default (follow game)
static int fgHotkeySavedOverride = -1;   // Override DLSSG Ratio with value before Off, -1 = Default
static bool inputFps = false;
static bool inputFpsCycle = false;
static uint64_t lastInputTick = 0;
constexpr uint64_t debounceThreshold = 1000;

static bool hasGamepad = false;
static bool ffxInitTried = false;
static bool xefgInitTried = false;
static std::string windowTitle;
static std::string selectedUpscalerName = "";
static Upscaler currentBackend = Upscaler::Reset;
static std::string currentBackendName = "";
static int refreshRate = 0;
static ImVec2 lastPosition(-1000.0f, -1000.0f);

static ImVec2 splashPosition(-1000.0f, -1000.0f);
static ImVec2 splashSize(0.0f, 0.0f);
static double splashStart = 0.0;
static double splashLimit = 0.0;
static std::vector<std::string> splashText = { "Cope smarter, not harder",
                                               "Coping is strong with this one...",
                                               "This is where the fun begins...",
                                               "Got any more of them scalers?...",
                                               "Fake pixels and even faker frames...",
                                               "Fake frames, get your fake frames...",
                                               "I'm here to kick pixels and chew frames...",
                                               "I find your lack of supersampling disturbing...",
                                               "Frame by frame, I scale-up!",
                                               "Resistance is futile. Your pixels will be upscaled.",
                                               "I've got 99 problems, but low-res ain't one.",
                                               "It's over, DLSS, I have the higher ground!",
                                               "This isn't the resolution you're looking for",
                                               "To infinity and beyond... with ray tracing off",
                                               "I have a bad feeling about this frame pacing",
                                               "It's Dangerous to Go Alone-Take This Upscaler",
                                               "Upscaled beyond recognition.",
                                               "Trust the process. Ignore the shimmer.",
                                               "Real fake frames. Certified.",
                                               "The illusion of performance",
                                               "This upscaler belongs in a museum!",
                                               "Because native rendering is overrated.",
                                               "The more you upscaler, the more you save",
                                               "It's never too late to buy a better GPU",
                                               "We don't need real pixels where we're going",
                                               "Did you know that Intel released XeFG for everyone?",
                                               "MFG totally works with Nukem's 100%% no scam",
                                               "Some of those pixels might even be real!",
                                               "Just don't look too closely at the image",
                                               "Even supports \"software\" XeSS!",
                                               "It's too blurry to go alone, take RCAS with you",
                                               "Thanks nitec, back to you nitec",
                                               "Tested and approved by By-U",
                                               "0.8 was an inside job",
                                               "FSR4 DP4a wenETA, AMD plz",
                                               "OptiCopers, assemble!",
                                               "The Way It's Meant To Be Upscaled",
                                               "Your game may not even crash today",
                                               "Expanded and Enhanced",
                                               "It's only my 5th crash today",
                                               "Latency with FG? But I have good internet",
                                               "Console peasants can't do that",
                                               "Hope you don't have a good eyesight",
                                               "Such an aggressive upscaling? A bold move",
                                               "I almost don't feel the input lag",
                                               "And that's how you get to 60 FPS",
                                               "Together We Upscale",
                                               "For upscalers, by upscalers",
                                               "Opti Sports, it's in the sampling",
                                               "Render in your world. Upscale in ours",
                                               "All your pixels are belong to us",
                                               "Upscaling for the masses, not the classes",
                                               "Generating discord since 2023",
                                               "Enabling DLSS since 2023",
                                               "[REDACTED] never looked better",
                                               "Free and always free",
                                               "Getting unshackled from green chains in progress...",
                                               "Who's Nukem anyway?",
                                               "Compiling shaders... ETA: 05h:49m",
                                               "Did you really just pay 70 EUR for this game?!",
                                               "Guess who forgot about a nullptr check again",
                                               "AI can't outslop this",
                                               "Guess we're pre-alpha build demos now",
                                               "New app on the block - TH",
                                               "One more stutter and I might lose it",
                                               "Mostly stable, unlike the driver",
                                               "Vul... what? ~AMD",
                                               "My 8 points are floating",
                                               "No floating here - I'm strictly between -128 and 127",
                                               "Fake it til you bake it",
                                               "Worst case just turn it off and on",
                                               "*On a generative damage control mode at geometry level*",
                                               "Deep Learning Slop Sampling 5",
                                               "2D AI filters, now powered by just 2x 5090s",
                                               "Neural Slop Sampling with DLSS5",
                                               "DLSS 5 - the way it's meant to be slopped",
                                               "Just when I think I'm out, they scale me back in",
                                               "Like going in the first gear on the highway",
                                               "Nitec's Bizarre Upscaling",
                                               "\"Framegen really attracts some strange clientelle\"",
                                               "How to remove those corny messages?!",
                                               "I don't even know what I'm doing here",
                                               "Stop tweaking settings and play already",
                                               "Oh great, another potato PC",
                                               "XeFG is King but who's the Queen?",
                                               "Native resolution? You must be joking",
                                               "Enjoy your fake frames",
                                               "Don't read this",
                                               "You know I can see your GPU?",
                                               "Frame gen will be working overtime in this one",
                                               "Hi",
                                               "Good to see you",
                                               "How are you doing?",
                                               "If the game crashes then it's NOT our fault",
                                               "<Your funny text goes here>" };

static std::string updateNoticeTag;
static std::string updateNoticeUrl;
static float lastMenuScale = 0.0f;
static CustomOptional<uint32_t> comboPreset { 0 };
static int lastKey = 0;
static bool capturingKey = false;
static int selectedMenuTab = 0;
static const char* requestedMenuTab = nullptr; // Label of a tab to switch to on the next frame

template <typename T, size_t N> struct RingBuffer
{
    std::array<T, N> data {};
    size_t head { 0 };
    size_t count { N };
    double sum { 0.0 };

    RingBuffer() { data.fill(static_cast<T>(0)); }

    void Push(T v)
    {
        if (count == N)
        {
            sum -= data[head];
        }
        else
        {
            ++count;
        }
        data[head] = v;
        sum += v;
        head = (head + 1) % N;
    }

    size_t Size() const { return N; }

    T At(size_t i) const
    {
        size_t start = head;
        return data[(start + i) % N];
    }

    float Average() const { return count > 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f; }
};

const int plotWidth = 360;
static RingBuffer<float, plotWidth> gFrameTimes;
static RingBuffer<float, plotWidth> gUpscalerTimes;
static RingBuffer<float, plotWidth> gSystemLatencies;
static RingBuffer<float, plotWidth> gFrameLatencies;
static RingBuffer<float, plotWidth> gInputLatencies;

struct LatencyOverlayState
{
    double systemLatencyMs = 0.0;
    double avgSystemLatencyMs = 0.0;
    double frameLatencyMs = 0.0;
    double avgFrameLatencyMs = 0.0;
    double inputLatencyMs = 0.0;
    double avgInputLatencyMs = 0.0;
    double reprojSavedMs = 0.0;
    double reprojGpuMs = 0.0;
    float reprojWarpDeg = 0.0f;
    bool reprojActive = false;
    bool reprojLateLatch = false;
};

static LatencyOverlayState gLatencyOverlay {};

// FPS overlay fonts offered in the menu, from the Windows fonts folder
static const std::pair<const char*, const char*> overlayFonts[] = {
    { "Segoe UI", "segoeui.ttf" },
    { "Segoe UI Semilight", "segoeuisl.ttf" },
    { "Segoe UI Semibold", "seguisb.ttf" },
    { "Segoe UI Bold", "segoeuib.ttf" },
    { "Segoe UI Italic", "segoeuii.ttf" },
    { "Segoe UI Black", "seguibl.ttf" },
    { "Segoe UI Variable", "SegUIVar.ttf" },
    { "Bahnschrift", "bahnschrift.ttf" },
    { "Consolas", "consola.ttf" },
    { "Consolas Bold", "consolab.ttf" },
    { "Consolas Italic", "consolai.ttf" },
    { "Cascadia Mono", "CascadiaMono.ttf" },
    { "Cascadia Code", "CascadiaCode.ttf" },
    { "Unispace Bold", "unispace bd.ttf" },
    { "Lucida Console", "lucon.ttf" },
    { "Lucida Sans Unicode", "l_10646.ttf" },
    { "Courier New", "cour.ttf" },
    { "Courier New Bold", "courbd.ttf" },
    { "Arial", "arial.ttf" },
    { "Arial Bold", "arialbd.ttf" },
    { "Arial Black", "ariblk.ttf" },
    { "Verdana", "verdana.ttf" },
    { "Verdana Bold", "verdanab.ttf" },
    { "Tahoma", "tahoma.ttf" },
    { "Tahoma Bold", "tahomabd.ttf" },
    { "Calibri", "calibri.ttf" },
    { "Calibri Bold", "calibrib.ttf" },
    { "Trebuchet MS", "trebuc.ttf" },
    { "Trebuchet MS Bold", "trebucbd.ttf" },
    { "Century Gothic", "GOTHIC.TTF" },
    { "Century Gothic Bold", "GOTHICB.TTF" },
    { "Franklin Gothic Medium", "framd.ttf" },
    { "Franklin Gothic Demi", "FRADM.TTF" },
    { "Corbel", "corbel.ttf" },
    { "Corbel Bold", "corbelb.ttf" },
    { "Candara", "Candara.ttf" },
    { "Candara Bold", "Candarab.ttf" },
    { "Constantia", "constan.ttf" },
    { "Constantia Bold", "constanb.ttf" },
    { "Palatino Linotype", "pala.ttf" },
    { "Palatino Linotype Bold", "palab.ttf" },
    { "Georgia", "georgia.ttf" },
    { "Georgia Bold", "georgiab.ttf" },
    { "Garamond", "GARA.TTF" },
    { "Garamond Bold", "GARABD.TTF" },
    { "Sitka Text", "Sitka.ttc" },
    { "Sylfaen", "sylfaen.ttf" },
    { "Times New Roman", "times.ttf" },
    { "Times New Roman Bold", "timesbd.ttf" },
    { "Comic Sans MS", "comic.ttf" },
    { "Comic Sans MS Bold", "comicbd.ttf" },
    { "Impact", "impact.ttf" },
};

// FPS overlay rows, FpsOverlayRows lists their keys. A graph row follows its text row.
enum OverlayRow : int
{
    OverlayRow_Fps,
    OverlayRow_Upscale,
    OverlayRow_FrameTime,
    OverlayRow_FrameTimeGraph,
    OverlayRow_UpscalerTime,
    OverlayRow_UpscalerTimeGraph,
    OverlayRow_LowLatency,
    OverlayRow_SystemLatency,
    OverlayRow_SystemLatencyGraph,
    OverlayRow_FrameLatency,
    OverlayRow_FrameLatencyGraph,
    OverlayRow_InputLatency,
    OverlayRow_InputLatencyGraph,
    OverlayRow_COUNT,
};

static const char* overlayRowKeys[] = {
    "fps",           "upscale",       "frametime",       "frametimegraph",    "upscaler",
    "upscalergraph", "lowlatency",    "systemlatency",   "systemlatencygraph", "framelatency",
    "framelatencygraph", "inputlatency", "inputlatencygraph"
};
static_assert(std::size(overlayRowKeys) == OverlayRow_COUNT);
static const char* overlayRowNames[] = {
    "FPS",             "Upscale Ratio",         "Frame Time",          "Frame Time Graph",
    "Upscaler Time",   "Upscaler Time Graph",   "Low Latency Timings", "System Latency",
    "System Latency Graph", "Frame Latency",    "Frame Latency Graph", "Input Latency",
    "Input Latency Graph"
};
static_assert(std::size(overlayRowNames) == OverlayRow_COUNT);
static const char* overlayRowTips[] = {
    "The FPS, the frame generation and the upscaler, FPS Row below sets what's shown",
    "Render -> output resolution and upscale ratio, while upscaling",
    "The last frame time and the average",
    "The frame times of the last frames",
    "The upscaler's last time and the average",
    "The upscaler's times of the last frames",
    "Timings of the frame from the low latency markers, while there are any",
    "Estimated end-to-end input-to-photon system latency (shows ms saved when reprojection is active)",
    "System latency over the last frames",
    "Render pipeline frame latency (sim start to GPU completion / present)",
    "Frame latency over the last frames",
    "Effective mouse/input-to-camera latency (drops dramatically when reprojection is active)",
    "Input latency over the last frames",
};
static_assert(std::size(overlayRowTips) == OverlayRow_COUNT);

struct OverlayRowEntry
{
    int row;
    bool shown;
};

// An overlay type's rows from top to bottom (left to right when horizontal), the hidden ones too so Custom keeps
// their place
static std::vector<OverlayRowEntry> OverlayRows(FpsOverlay type)
{
    auto config = Config::Instance();

    if (type == FpsOverlay_LatencyGraphs)
    {
        std::vector<OverlayRowEntry> rows;
        for (int row = 0; row < OverlayRow_COUNT; row++)
        {
            bool shown = (row == OverlayRow_Fps || row == OverlayRow_Upscale || row == OverlayRow_FrameTime ||
                          row == OverlayRow_SystemLatency || row == OverlayRow_SystemLatencyGraph ||
                          row == OverlayRow_FrameLatency || row == OverlayRow_FrameLatencyGraph ||
                          row == OverlayRow_InputLatency || row == OverlayRow_InputLatencyGraph);
            if (row == OverlayRow_Upscale)
                shown = shown && config->FpsOverlayShowRatio.value_or_default();
            rows.push_back({ row, shown });
        }
        return rows;
    }

    if (type != FpsOverlay_Custom)
    {
        // The lowest type that shows the row, each type shows more than the one before
        static constexpr FpsOverlay shownFrom[] = {
            FpsOverlay_JustFPS,
            FpsOverlay_Simple,
            FpsOverlay_Detailed,
            FpsOverlay_DetailedGraph,
            FpsOverlay_Full,
            FpsOverlay_FullGraph,
            FpsOverlay_LowLatencyTimings,
            FpsOverlay_LowLatencyTimings,
            FpsOverlay_LatencyGraphs,
            FpsOverlay_LowLatencyTimings,
            FpsOverlay_LatencyGraphs,
            FpsOverlay_LowLatencyTimings,
            FpsOverlay_LatencyGraphs,
        };
        static_assert(std::size(shownFrom) == OverlayRow_COUNT);

        std::vector<OverlayRowEntry> rows;

        for (int row = 0; row < OverlayRow_COUNT; row++)
        {
            bool shown = type >= shownFrom[row];

            if (row == OverlayRow_Upscale)
                shown = shown && config->FpsOverlayShowRatio.value_or_default();

            rows.push_back({ row, shown });
        }

        return rows;
    }

    if (!config->FpsOverlayRows.has_value())
        return OverlayRows(FpsOverlay_FullGraph);

    std::vector<OverlayRowEntry> rows;
    std::stringstream keys(config->FpsOverlayRows.value());
    std::string key;

    auto listed = [&](int row)
    { return std::any_of(rows.begin(), rows.end(), [row](const OverlayRowEntry& entry) { return entry.row == row; }); };

    while (std::getline(keys, key, ','))
    {
        std::string_view name = key;
        while (!name.empty() && std::isspace((unsigned char) name.front()))
            name.remove_prefix(1);
        while (!name.empty() && std::isspace((unsigned char) name.back()))
            name.remove_suffix(1);

        const bool shown = !name.starts_with('-');
        if (!shown)
            name.remove_prefix(1);

        for (int row = 0; row < OverlayRow_COUNT; row++)
        {
            if (name == overlayRowKeys[row] && !listed(row))
                rows.push_back({ row, shown });
        }
    }

    for (int row = 0; row < OverlayRow_COUNT; row++)
    {
        if (!listed(row))
            rows.push_back({ row, false });
    }

    return rows;
}

static void SetOverlayRows(const std::vector<OverlayRowEntry>& rows)
{
    std::string keys;

    for (const auto& entry : rows)
        keys += (keys.empty() ? "" : ",") + std::string(entry.shown ? "" : "-") + overlayRowKeys[entry.row];

    Config::Instance()->FpsOverlayRows = keys;
}

static FpsOverlayFpsRow OverlayFpsRow(FpsOverlay type)
{
    switch (type)
    {
    case FpsOverlay_JustFPS:
        return FpsOverlayFpsRow_JustFps;

    case FpsOverlay_Simple:
        return FpsOverlayFpsRow_FrameTime;

    case FpsOverlay_Custom:
        return Config::Instance()->FpsOverlayFpsRowType.value_or_default();

    default:
        return FpsOverlayFpsRow_Average;
    }
}

// The digits each number of an FPS overlay value needs to keep the most it had this session, so values start as far
// left as they can and don't move back and forth as they change
static std::vector<int> OverlayValuePadding(const char* id, std::string_view text)
{
    static std::unordered_map<std::string, std::vector<int>> mostDigits;
    auto& most = mostDigits[id];

    std::vector<int> padding;
    size_t i = 0;

    while (i < text.size())
    {
        if (text[i] < '0' || text[i] > '9')
        {
            i++;
            continue;
        }

        const size_t start = i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            i++;

        const int digits = static_cast<int>(i - start);
        const size_t number = padding.size();

        if (number == most.size())
            most.push_back(digits);
        else
            most[number] = std::max(most[number], digits);

        padding.push_back(most[number] - digits);
    }

    return padding;
}

// FPS overlay font, loaded between frames when FpsOverlayFont or its rasterizer settings change
static ImFont* gOverlayFont = nullptr;
static std::string gOverlayFontName;
static float gOverlayLetterSpacing = 0.0f;

static std::filesystem::path OverlayFontPath(const std::string& name)
{
    std::filesystem::path path(name);

    if (path.has_parent_path())
        return path;

    static const std::filesystem::path fontsDir = []()
    {
        wchar_t windowsDir[MAX_PATH] {};
        GetWindowsDirectoryW(windowsDir, MAX_PATH);
        return std::filesystem::path(windowsDir) / L"Fonts";
    }();

    return fontsDir / path;
}

static void UpdateOverlayFont()
{
    auto config = Config::Instance();
    auto wanted = config->FpsOverlayFont.value_or("");
    const float letterSpacing = config->FpsOverlayLetterSpacing.value_or_default();

    if (wanted == gOverlayFontName && std::abs(letterSpacing - gOverlayLetterSpacing) < 0.001f)
    {
        return;
    }

    gOverlayFontName = wanted;
    gOverlayLetterSpacing = letterSpacing;

    auto& io = ImGui::GetIO();

    if (gOverlayFont != nullptr)
    {
        io.Fonts->RemoveFont(gOverlayFont);
        gOverlayFont = nullptr;
    }

    if (wanted.empty() && std::abs(letterSpacing) < 0.01f)
        return;

    // The menu keeps its font, the first one added would become the default
    if (io.FontDefault == nullptr)
        io.FontDefault = io.Fonts->Fonts.empty() ? io.Fonts->AddFontDefault() : io.Fonts->Fonts[0];

    ImFontConfig fontConfig;
    fontConfig.GlyphExtraAdvanceX = letterSpacing;

    if (!wanted.empty())
    {
        auto path = OverlayFontPath(wanted);

        if (!std::filesystem::exists(path))
        {
            LOG_WARN("FPS overlay font not found: {}", wstring_to_string(path.wstring()));
            return;
        }

        gOverlayFont = io.Fonts->AddFontFromFileTTF(wstring_to_string(path.wstring()).c_str(), fontSize, &fontConfig);
    }
    else if (config->UseHQFont.value_or_default())
    {
        if (config->TTFFontPath.has_value())
        {
            gOverlayFont = io.Fonts->AddFontFromFileTTF(wstring_to_string(config->TTFFontPath.value()).c_str(),
                                                        fontSize, &fontConfig, io.Fonts->GetGlyphRangesDefault());
        }
        else
        {
            gOverlayFont = io.Fonts->AddFontFromMemoryCompressedBase85TTF(hack_compressed_compressed_data_base85,
                                                                          fontSize, &fontConfig);
        }
    }
}

// FPS overlay colors are stored as 0xRRGGBB
static ImVec4 RgbToColor(uint32_t rgb)
{
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, 1.0f);
}

static uint32_t ColorToRgb(const float* color)
{
    auto channel = [](float c) { return (uint32_t) std::lround(std::clamp(c, 0.0f, 1.0f) * 255.0f); };
    return (channel(color[0]) << 16) | (channel(color[1]) << 8) | channel(color[2]);
}

struct FsExistsCache
{
    std::wstring lastPath;
    bool cached { false };
    std::chrono::steady_clock::time_point nextRefresh { std::chrono::steady_clock::time_point::min() };
    std::chrono::milliseconds interval { 2000 };

    bool Get(const std::filesystem::path& path)
    {
        auto now = std::chrono::steady_clock::now();
        if (path != lastPath || now >= nextRefresh)
        {
            lastPath = path;
            cached = std::filesystem::exists(path);
            nextRefresh = now + interval;
        }
        return cached;
    }
};

static FsExistsCache nukemsExists;
static FsExistsCache enablerExists;

struct FlagDefinition
{
    std::string name;
    uint32_t mask;
    std::string description;
};

inline std::string StrFmt(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int len = std::vsnprintf(nullptr, 0, fmt, args);
    va_end(args);
    std::string out(len, '\0');
    va_start(args, fmt);
    std::vsnprintf(out.data(), len + 1, fmt, args);
    va_end(args);
    return out;
}

static std::string NameWithVersion(IFeature* feature)
{
    const auto version = feature->Version();
    return StrFmt("%s %u.%u.%u", feature->ShortName().c_str(), version.major, version.minor, version.patch);
}

// CARDS -----------------------------
static void DrawCardTitle(const char* label)
{
    ImGui::TextUnformatted(label, ImGui::FindRenderedTextEnd(label));

    // Spacing below is not an item the tooltips should attach to
    const ImRect titleRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const ImGuiID titleId = ImGui::GetItemID();

    ImGui::Spacing();

    // HoveredRect has to reflect the mouse, IsItemHovered trusts it
    const ImGuiItemStatusFlags hovered =
        ImGui::IsMouseHoveringRect(titleRect.Min, titleRect.Max) ? ImGuiItemStatusFlags_HoveredRect : 0;
    ImGui::SetLastItemData(titleId, 0, hovered, titleRect);
}

// Used instead of ImGui::SeparatorText. The first one in a card becomes the title of the card
static void SectionTitle(const char* label)
{
    if (!ScopedCard::TryTitle(label))
        ImGui::SeparatorText(label);
}

ScopedCard::ScopedCard(const char* title)
{
    // Cards don't nest, an inner one only gives a title to the outer one
    if (_current != nullptr)
    {
        if (title != nullptr)
            SectionTitle(title);

        return;
    }

    const ImGuiStyle& style = ImGui::GetStyle();

    _window = ImGui::GetCurrentWindow();
    _pad = ImVec2(style.WindowPadding.x, style.WindowPadding.y * 0.75f);
    _min = _window->DC.CursorPos;
    _width = ImGui::GetContentRegionAvail().x;

    // Content goes to the channel 1, the background is added to the channel 0 once the height is known
    _splitter.Split(_window->DrawList, 2);
    _splitter.SetCurrentChannel(_window->DrawList, 1);

    _window->DC.CursorPos.y += _pad.y;
    ImGui::Indent(_pad.x);

    // GetContentRegionAvail (used by child windows) reads ContentRegionRect, so both need the padding
    _oldWorkRectMaxX = _window->WorkRect.Max.x;
    _oldContentRectMaxX = _window->ContentRegionRect.Max.x;
    _window->WorkRect.Max.x -= _pad.x;
    _window->ContentRegionRect.Max.x -= _pad.x;

    _contentStartY = _window->DC.CursorPos.y;
    _active = true;
    _current = this;

    if (title != nullptr)
        DrawTitle(title);
}

void ScopedCard::DrawTitle(const char* label)
{
    // Title sits on the top border, like a group box
    _window->DC.CursorPos.y = _min.y;
    DrawCardTitle(label);

    _titleMin = ImGui::GetItemRectMin();
    _titleMax = ImGui::GetItemRectMax();
    _hasTitle = true;
}

ScopedCard::~ScopedCard()
{
    if (!_active)
        return;

    _current = nullptr;

    const ImGuiStyle& style = ImGui::GetStyle();
    ImDrawList* drawList = _window->DrawList;

    ImGui::Unindent(_pad.x);
    _window->WorkRect.Max.x = _oldWorkRectMaxX;
    _window->ContentRegionRect.Max.x = _oldContentRectMaxX;

    // Nothing was drawn, skip the rectangle
    if (_window->DC.CursorPos.y <= _contentStartY)
    {
        _splitter.Merge(drawList);
        _window->DC.CursorPos.y = _min.y;
        return;
    }

    const float bottom = _window->DC.CursorPos.y - style.ItemSpacing.y + _pad.y;
    const ImVec2 max(_min.x + _width, bottom);

    _splitter.SetCurrentChannel(drawList, 0);

    const ImU32 borderColor = ImGui::GetColorU32(ImGuiCol_Separator);

    if (_hasTitle)
    {
        // Same half pixel offsets as AddRect. Top line goes through the middle of the title, with a gap for it
        const float r = style.ChildRounding;
        const float gap = style.ItemInnerSpacing.x;
        const ImVec2 a(_min.x + 0.5f, std::floor((_titleMin.y + _titleMax.y) * 0.5f) + 0.5f);
        const ImVec2 b(max.x - 0.49f, max.y - 0.49f);

        drawList->PathLineTo(ImVec2(_titleMax.x + gap, a.y));
        drawList->PathArcToFast(ImVec2(b.x - r, a.y + r), r, 9, 12);
        drawList->PathArcToFast(ImVec2(b.x - r, b.y - r), r, 0, 3);
        drawList->PathArcToFast(ImVec2(a.x + r, b.y - r), r, 3, 6);
        drawList->PathArcToFast(ImVec2(a.x + r, a.y + r), r, 6, 9);
        drawList->PathLineTo(ImVec2(_titleMin.x - gap, a.y));
        drawList->PathStroke(borderColor, ImDrawFlags_None, 1.0f);
    }
    else
    {
        drawList->AddRect(_min, max, borderColor, style.ChildRounding);
    }

    _splitter.Merge(drawList);

    // Registers the size of the card and leaves a gap before the next one
    _window->DC.CursorPos.y = bottom;
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

bool ScopedCard::TryTitle(const char* label)
{
    if (_current == nullptr || _current->_hasTitle)
        return false;

    // Only when it's the very first thing in the card
    if (ImGui::GetCurrentWindow() != _current->_window || _current->_window->DC.CursorPos.y != _current->_contentStartY)
        return false;

    _current->DrawTitle(label);

    return true;
}

bool ScopedCard::Shows(const char* id)
{
    // Inside of a card everything belongs to that card
    return _filter == nullptr || _current != nullptr || strcmp(_filter, id) == 0;
}

void ScopedCard::SetFilter(const char* id) { _filter = id; }

void MenuCommon::RenderCard(RenderMenuContext& ctx, void (*render)(RenderMenuContext&))
{
    ScopedCard card;
    render(ctx);
}

void MenuCommon::UpdateManualInput(HWND targetHwnd)
{
    OptiInput::BeginFrame(targetHwnd);

    const auto config = Config::Instance();

    auto CheckShortcut = [&](int vk, bool& inputFlag, const char* logMessage)
    {
        if (inputFlag)
            return;

        if (vk <= 0 || vk >= 256)
            return;

        if (OptiInput::IsKeyReleased(vk))
        {
            lastKey = vk;
            // receivingWmInputs = false;
            inputFlag = true;
            LOG_DEBUG("{}", logMessage);
        }
    };

    const auto currentTick = GetTickCount64();
    const bool canAcceptInputs = lastInputTick + debounceThreshold < currentTick;

    if (!capturingKey && canAcceptInputs)
    {
        CheckShortcut(config->ShortcutKey.value_or_default(), inputMenu, "Menu key pressed, will be switching menu");
        CheckShortcut(config->FpsShortcutKey.value_or_default(), inputFps, "Menu key pressed, will be switching FPS");
        CheckShortcut(config->FGShortcutKey.value_or_default(), inputFG, "Menu key pressed, will be switching FG mode");
        CheckShortcut(config->FpsCycleShortcutKey.value_or_default(), inputFpsCycle,
                      "Menu key pressed, will be switching FPS mode");
    }
    else if (capturingKey)
    {
        lastInputTick = currentTick;
    }

    lastKey = OptiInput::GetLastPressedKey();
}

void MenuCommon::ShowTooltip(const char* tip)
{
    if (tip != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(tip);
        ImGui::EndTooltip();
    }
}

template <typename TOption>
bool MenuCommon::ConfigCheckbox(const char* label, TOption& option, const char* tip, bool needsRestart)
{
    bool value = option.value_or_default();
    const bool changed = ImGui::Checkbox(label, &value);

    if (changed)
        option = value;

    if (tip != nullptr)
    {
        if (needsRestart)
            ShowTooltip((std::string(tip) + "\n\nAfter changing this option, please Save Settings.\n"
                                            "It will be applied on next launch.")
                            .c_str());
        else
            ShowTooltip(tip);
    }

    return changed;
}

void MenuCommon::ShowResetButton(CustomOptional<bool, NoDefault>* initFlag, std::string buttonName)
{
    ImGui::SameLine();

    ImGui::BeginDisabled(!initFlag->has_value());

    if (ImGui::Button(buttonName.c_str()))
    {
        initFlag->reset();
        ReInitUpscaler();
    }

    ImGui::EndDisabled();
}

inline void MenuCommon::ReInitUpscaler()
{
    if (!State::Instance().currentFeature)
        return;

    // currentBackend is only updated while the menu is drawn
    State::Instance().newBackend = State::Instance().currentFeature->GetUpscalerType();

    MARK_ALL_BACKENDS_CHANGED();
}

void MenuCommon::SeparatorWithHelpMarker(const char* label, const char* tip)
{
    SectionTitle(label);
    ShowTooltip(tip);
}

bool MenuCommon::SliderUInt(const char* label, uint32_t* v, uint32_t v_min, uint32_t v_max, const char* format,
                            ImGuiSliderFlags flags)
{
    return ImGui::SliderScalar(label, ImGuiDataType_U32, v, &v_min, &v_max, format, flags);
}

class Keybind
{
    std::string name;
    int id;
    bool waitingForKey = false;

  public:
    Keybind(std::string name, int id) : name(name), id(id) {}

    static std::string KeyNameFromVirtualKeyCode(USHORT virtualKey)
    {
        if (virtualKey == (USHORT) UnboundKey)
            return "Unbound";

        UINT scanCode = MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC);

        // Keys like Home would display as Num 0 without this fix
        switch (virtualKey)
        {
        case VK_INSERT:
        case VK_DELETE:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_NUMLOCK:
        case VK_DIVIDE:
        case VK_RCONTROL:
        case VK_RMENU:
            scanCode |= 0xE000;
            break;
        }

        LONG lParam = (scanCode & 0xFF) << 16;
        if (scanCode & 0xE000)
            lParam |= 1 << 24;

        wchar_t buf[64] = {};
        if (GetKeyNameTextW(lParam, buf, static_cast<int>(std::size(buf))) != 0)
            return wstring_to_string(buf);

        return "Unknown";
    }

    void Render(CustomOptional<int>& configKey)
    {
        ImGui::PushID(id);
        if (ImGui::Button(name.c_str()))
        {
            waitingForKey = true;
            capturingKey = true;
            lastKey = 0;
        }
        ImGui::PopID();

        if (waitingForKey)
        {
            ImGui::SameLine();
            ImGui::Text("Press any key...");

            if (lastKey == 0 || lastKey == VK_LBUTTON || lastKey == VK_RBUTTON || lastKey == VK_MBUTTON)
                return;

            if (lastKey == VK_ESCAPE)
            {
                waitingForKey = false;
                capturingKey = false;
                return;
            }

            if (lastKey == VK_BACK)
                lastKey = UnboundKey;

            configKey = lastKey;
            waitingForKey = false;
            capturingKey = false;
            return;
        }

        ImGui::SameLine();
        ImGui::Text(KeyNameFromVirtualKeyCode(configKey.value_or_default()).c_str());

        ImGui::SameLine();
        ImGui::PushID(id);
        if (ImGui::Button("R"))
        {
            configKey.reset();
        }
        ImGui::PopID();
    }
};

static void ApplyUpscalerSelection(API api, Upscaler target)
{
    auto config = Config::Instance();
    auto& state = State::Instance();

    if (target == Upscaler::XeSS)
    {
        config->DisableReactiveMask.reset();
        config->DlssReactiveMaskBias.reset();
    }

    if (!state.changeBackend.empty())
    {
        state.newBackend = target;
        MARK_ALL_BACKENDS_CHANGED();
    }
    else
    {
        if (api == DX11)
            config->Dx11Upscaler = target;
        else if (api == DX12)
            config->Dx12Upscaler = target;
        else
            config->VulkanUpscaler = target;

        state.newBackend = Upscaler::Reset;
        config->SaveIni();
    }
}

Upscaler MenuCommon::GetBackendCode(const API api)
{
    if (auto feature = State::Instance().currentFeature)
        return feature->GetUpscalerType();

    Upscaler upscaler;

    if (api == DX11)
        upscaler = Config::Instance()->Dx11Upscaler.value_or_default();
    else if (api == DX12)
    {
        if (Config::Instance()->Dx12Upscaler.has_value())
            upscaler = Config::Instance()->Dx12Upscaler.value();
        else if (IdentifyGpu::getPrimaryGpu().fsr4Support != FSR4Support::None)
            upscaler = Upscaler::FFX;
        else
            upscaler = Config::Instance()->Dx12Upscaler.value_or_default();
    }
    else
        upscaler = Config::Instance()->VulkanUpscaler.value_or_default();

    return upscaler;
}

void MenuCommon::GetCurrentBackendInfo(const API api, Upscaler& upscaler, std::string* name)
{
    upscaler = GetBackendCode(api);
    *name = UpscalerDisplayName(upscaler, api);
}

// Custom upscaler setting of the API, nullptr when it has none
static CustomOptional<std::string, NoDefault>* CustomUpscalerSetting(API api)
{
    if (api == API::DX12)
        return &Config::Instance()->CustomUpscaler;

    if (api == API::Vulkan)
        return &Config::Instance()->CustomUpscalerVk;

    return nullptr;
}

// Custom upscaler picked for native DX12 FFX or DLSS, or native Vulkan FFX, empty for the regular ones
static std::string SelectedCustom(Upscaler upscaler, API api)
{
    if (api == API::DX12)
    {
        auto custom = Config::Instance()->CustomUpscaler.value_or("");

        return (upscaler == Upscaler::FFX && CustomProviders::IsFfx(custom)) ||
                       (upscaler == Upscaler::DLSS && CustomProviders::IsDlss(custom))
                   ? custom
                   : "";
    }

    if (api == API::Vulkan)
    {
        auto custom = Config::Instance()->CustomUpscalerVk.value_or("");
        return upscaler == Upscaler::FFX && CustomProviders::IsFfxVk(custom) ? custom : "";
    }

    return "";
}

// Loaded custom FFX upscaler picked for the API, nullptr for the regular ones
static CustomFfxModule* SelectedCustomFfx(const std::string& name, API api)
{
    if (name.empty())
        return nullptr;

    return api == API::Vulkan ? FfxApiProxy::FindCustomUpscalerVk(name) : FfxApiProxy::FindCustomUpscalerDx12(name);
}

// List of upscalers reported by FFX for a given backend, nullptr if the backend doesn't use FFX
static State::FfxVersionList* GetFfxVersionList(Upscaler upscaler, API api)
{
    if (upscaler == Upscaler::FFX_on12 || (upscaler == Upscaler::FFX && api == API::DX12))
        return &State::Instance().ffxUpscalerVersionsDx12;

    if (upscaler == Upscaler::FFX && api == API::Vulkan)
        return &State::Instance().ffxUpscalerVersionsVk;

    return nullptr;
}

static std::string TruncateVersionToThreeSegments(std::string_view version)
{
    size_t i = 0;
    while (i < version.size())
    {
        if (!std::isdigit(static_cast<unsigned char>(version[i])))
        {
            ++i;
            continue;
        }

        const size_t start = i;
        size_t segments = 0;
        size_t thirdEnd = std::string_view::npos;

        while (i < version.size())
        {
            const size_t segStart = i;
            while (i < version.size() && std::isdigit(static_cast<unsigned char>(version[i])))
                ++i;
            if (i == segStart)
                break;

            ++segments;
            if (segments == 3)
                thirdEnd = i;

            if (i < version.size() && version[i] == '.' && i + 1 < version.size() &&
                std::isdigit(static_cast<unsigned char>(version[i + 1])))
            {
                ++i;
            }
            else
            {
                break;
            }
        }

        if (segments >= 4 && thirdEnd != std::string_view::npos)
        {
            std::string result;
            result.reserve(version.size() - (i - thirdEnd));
            result.append(version.substr(0, thirdEnd));
            result.append(version.substr(i));
            return result;
        }
    }

    return std::string(version);
}

static std::string FormatFsrVersionLabel(std::string_view raw)
{
    std::string normalized(raw);
    for (char& ch : normalized)
    {
        if (ch == '_')
            ch = ' ';
    }

    const size_t first = normalized.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const size_t last = normalized.find_last_not_of(" \t\r\n");
    normalized = normalized.substr(first, last - first + 1);

    // Normalize leading "fsr4.1.2" / "fsr 4.1.2" (case-insensitive) to "FSR 4.1.2"
    if (normalized.size() >= 4 && std::tolower(static_cast<unsigned char>(normalized[0])) == 'f' &&
        std::tolower(static_cast<unsigned char>(normalized[1])) == 's' &&
        std::tolower(static_cast<unsigned char>(normalized[2])) == 'r')
    {
        size_t pos = 3;
        while (pos < normalized.size() && normalized[pos] == ' ')
            ++pos;
        if (pos < normalized.size() && std::isdigit(static_cast<unsigned char>(normalized[pos])))
            return "FSR " + normalized.substr(pos);
    }

    return normalized;
}

template <typename Siblings>
static std::string FormatFsrDisplayLabel(std::string_view version, const Siblings& siblings)
{
    const std::string versionStr(version);
    const std::string truncated = TruncateVersionToThreeSegments(version);
    bool collides = false;

    for (const auto& other : siblings)
    {
        const std::string otherStr(other);
        if (_stricmp(otherStr.c_str(), versionStr.c_str()) != 0 &&
            _stricmp(TruncateVersionToThreeSegments(otherStr).c_str(), truncated.c_str()) == 0)
        {
            collides = true;
            break;
        }
    }

    return FormatFsrVersionLabel(collides ? versionStr : truncated);
}

static std::string EnsureFsrPrefix(const std::string& label)
{
    if (label.empty())
        return {};

    if (label.size() >= 4 && _strnicmp(label.c_str(), "FSR ", 4) == 0)
        return label;

    return StrFmt("FSR %s", label.c_str());
}

static const char* Fsr4ModelVariantName(FSR4Model model)
{
    switch (model)
    {
    case FSR4Model::FP8:
        return "FP8";
    case FSR4Model::INT8:
        return "INT8";
    case FSR4Model::INT8_2:
        return "INT8 (Compat)";
    case FSR4Model::INT8Lite:
        return "Lite (INT8)";
    default:
        return FSR4Models::Name(model);
    }
}

static std::string FormatFsr4ModelLabel(const std::string& activeVersion, FSR4Model model)
{
    const char* variant = Fsr4ModelVariantName(model);
    if (!activeVersion.empty())
        return StrFmt("%s %s", activeVersion.c_str(), variant);

    return variant;
}

static bool IsOn12(Upscaler upscaler)
{
    switch (upscaler)
    {
    case Upscaler::XeSS_on12:
    case Upscaler::FSR21_on12:
    case Upscaler::FSR22_on12:
    case Upscaler::FFX_on12:
    case Upscaler::DLSS_on12:
        return true;
    default:
        return false;
    }
}

// Name without the w/Dx12 suffix, that one is shown as a tag in the list instead
static std::string ShortUpscalerName(Upscaler upscaler, API api, int ffxIndex)
{
    if (auto versions = GetFfxVersionList(upscaler, api);
        versions != nullptr && ffxIndex >= 0 && ffxIndex < versions->names.size())
        return StrFmt("FSR %s", versions->names[ffxIndex]);

    switch (upscaler)
    {
    case Upscaler::XeSS_on12:
        return UpscalerDisplayName(Upscaler::XeSS);
    case Upscaler::FSR21_on12:
        return UpscalerDisplayName(Upscaler::FSR21);
    case Upscaler::FSR22_on12:
        return UpscalerDisplayName(Upscaler::FSR22);
    case Upscaler::FFX_on12:
        return UpscalerDisplayName(Upscaler::FFX, API::DX12);
    case Upscaler::DLSS_on12:
        return UpscalerDisplayName(Upscaler::DLSS);
    default:
        return UpscalerDisplayName(upscaler, api);
    }
}

static feature_version UpscalerSortVersion(Upscaler upscaler)
{
    switch (upscaler)
    {
    case Upscaler::FSR21:
    case Upscaler::FSR21_on12:
        return { 2, 1, 2 };
    case Upscaler::FSR22:
    case Upscaler::FSR22_on12:
        return { 2, 2, 1 };
    case Upscaler::FSR31:
        return { 3, 1, 2 };
    case Upscaler::FFX:
    case Upscaler::FFX_on12:
        return { 3, 1, 0 };
    default:
        return {};
    }
}

// Indices into the FFX version list, newest first
static std::vector<int> FfxVersionsNewestFirst(const State::FfxVersionList& versions)
{
    std::vector<int> order(versions.names.size());
    std::iota(order.begin(), order.end(), 0);

    std::stable_sort(order.begin(), order.end(), [&versions](int a, int b)
                     { return feature_version(versions.names[b]) < feature_version(versions.names[a]); });

    return order;
}

void MenuCommon::RenderUpscalerCombo(const API api, Upscaler currentUpscaler, const std::vector<Upscaler>& options)
{
    auto primaryGpu = IdentifyGpu::getPrimaryGpu();
    auto config = Config::Instance();
    const int ffxIndex = config->FfxUpscalerIndex.value_or_default();

    Upscaler targetBackend = State::Instance().newBackend;
    if (targetBackend == Upscaler::Reset)
        targetBackend = currentUpscaler;

    // FSR names already include the version, others only know theirs once running
    auto upscalerName = [&](Upscaler upscaler, int index)
    {
        auto feature = State::Instance().currentFeature;

        if (upscaler == currentUpscaler && !IsFsr(upscaler) && feature != nullptr)
            return NameWithVersion(feature);

        return ShortUpscalerName(upscaler, api, index);
    };

    const auto currentCustom = SelectedCustom(currentUpscaler, api);

    // Interop is only shown here, the list uses a tag for it
    auto selectedName = upscalerName(targetBackend, ffxIndex);
    if (auto custom = SelectedCustom(targetBackend, api); !custom.empty())
        selectedName = custom;
    else if (IsOn12(targetBackend))
        selectedName += " (Dx12)";

    if (!ImGui::BeginCombo("##UpscalerCombo", selectedName.c_str(), ImGuiComboFlags_HeightLargest))
        return;

    struct Entry
    {
        Upscaler upscaler;
        int ffxIndex; // Newest upscaler reported by FFX, -1 when not using FFX
        feature_version version;
        std::string custom; // Custom FFX or DLSS upscaler name
    };

    std::vector<Entry> entries;

    for (auto opt : options)
    {
        // Check if GPU is capable of a given backend
        if ((opt == Upscaler::DLSS || opt == Upscaler::DLSS_on12) && !primaryGpu.dlssCapable)
            continue;

        // Not all Intel GPUs support native DX11 XeSS but don't think we have a good way to check exactly
        if (opt == Upscaler::XeSS && api == API::DX11 && primaryGpu.vendorId != VendorId::Intel)
            continue;

        // Only the newest FFX upscaler is listed here, the rest are in the FFX Upscaler combo
        if (auto versions = GetFfxVersionList(opt, api); versions != nullptr)
        {
            if (versions == &State::Instance().ffxUpscalerVersionsVk)
                FFXFeature::EnsureVersionsVulkan();
            else
                FFXFeature::EnsureVersionsDx12();

            // Fall back to a generic entry if FFX couldn't be queried
            if (!versions->names.empty())
            {
                // Labelled with the remembered upscaler, sorted by the newest one so picking another FFX version
                // doesn't move the entry
                auto newest = FfxVersionsNewestFirst(*versions)[0];
                auto index = ffxIndex >= 0 && ffxIndex < versions->names.size() ? ffxIndex : newest;
                entries.push_back({ opt, index, feature_version(versions->names[newest]) });
                continue;
            }
        }

        entries.push_back({ opt, -1, UpscalerSortVersion(opt) });
    }

    // Custom ones are sorted after the regular ones, their names don't need versions
    // DLSS ones don't need a DLSS capable GPU
    if (api == API::DX12)
    {
        for (auto& name : CustomProviders::Scan().ffx)
            entries.push_back({ Upscaler::FFX, config->FfxUpscalerIndexFor(name).value_or_default(), {}, name });

        for (auto& name : CustomProviders::Scan().dlss)
            entries.push_back({ Upscaler::DLSS, -1, {}, name });
    }
    else if (api == API::Vulkan)
    {
        for (auto& name : CustomProviders::Scan().ffxVk)
            entries.push_back({ Upscaler::FFX, config->FfxUpscalerIndexFor(name).value_or_default(), {}, name });
    }

    // Upscaler of the GPU vendor goes first, FSRs are sorted by version, newest first
    // Stable sort keeps native ahead of w/Dx12
    auto group = [&primaryGpu](Upscaler upscaler)
    {
        int family = IsFsr(upscaler) ? 1 : (upscaler == Upscaler::DLSS || upscaler == Upscaler::DLSS_on12) ? 2 : 0;

        const int vendorFamily = primaryGpu.vendorId == VendorId::AMD      ? 1
                                 : primaryGpu.vendorId == VendorId::Nvidia ? 2
                                                                           : 0;

        return family == vendorFamily ? -1 : family;
    };

    std::stable_sort(entries.begin(), entries.end(),
                     [&group](const Entry& a, const Entry& b)
                     {
                         if (group(a.upscaler) != group(b.upscaler))
                             return group(a.upscaler) < group(b.upscaler);

                         return b.version < a.version;
                     });

    std::vector<std::string> customFfxNames;
    for (const auto& e : entries)
    {
        if (!e.custom.empty() && e.upscaler == Upscaler::FFX)
            customFfxNames.push_back(e.custom);
    }

    for (size_t i = 0; i < entries.size(); i++)
    {
        const auto& entry = entries[i];

        if (i > 0 && group(entry.upscaler) != group(entries[i - 1].upscaler))
            ImGui::Separator();

        std::string name;
        if (entry.custom.empty())
            name = upscalerName(entry.upscaler, entry.ffxIndex);
        else if (entry.upscaler == Upscaler::FFX)
            name = FormatFsrDisplayLabel(entry.custom, customFfxNames);
        else
            name = entry.custom;
        auto label = StrFmt("%s##%d%s", name.c_str(), (int) entry.upscaler, entry.custom.c_str());
        // Folder names in Dx12Upscaler aren't case sensitive
        const bool selected =
            currentUpscaler == entry.upscaler && _stricmp(currentCustom.c_str(), entry.custom.c_str()) == 0;

        if (ImGui::Selectable(label.c_str(), selected))
        {
            State::Instance().newBackend = entry.upscaler;

            // Regular and custom entries share an upscaler type, which the backend change check compares,
            // so a switch between them is applied directly here
            if (auto customSetting = CustomUpscalerSetting(api);
                !selected && (entry.upscaler == Upscaler::FFX || entry.upscaler == Upscaler::DLSS) &&
                customSetting != nullptr && entry.custom != customSetting->value_or(""))
            {
                if (entry.custom.empty())
                    customSetting->reset();
                else
                    *customSetting = entry.custom;

                ApplyUpscalerSelection(api, entry.upscaler);
            }
        }

        // Dimmed tags aligned to the right
        const char* tag = nullptr;

        if (!entry.custom.empty() && entry.upscaler == Upscaler::FFX)
            tag = "Custom";
        else if (entry.ffxIndex >= 0 && IsOn12(entry.upscaler))
            tag = "FFX Dx12";
        else if (entry.ffxIndex >= 0)
            tag = "FFX";
        else if (IsOn12(entry.upscaler))
            tag = "Dx12";
        else if (!entry.custom.empty())
            tag = "DLSS";

        if (tag != nullptr)
        {
            auto& style = ImGui::GetStyle();

            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - style.WindowPadding.x -
                                                                      ImGui::CalcTextSize(tag).x));
            ImGui::TextDisabled(tag);
        }
    }

    ImGui::EndCombo();
}

void MenuCommon::AddDx11Backends(Upscaler upscaler)
{
    RenderUpscalerCombo(API::DX11, upscaler,
                        { Upscaler::XeSS, Upscaler::FSR22, Upscaler::FSR31, Upscaler::XeSS_on12, Upscaler::FSR21_on12,
                          Upscaler::FSR22_on12, Upscaler::FFX_on12, Upscaler::DLSS, Upscaler::DLSS_on12 });
}

void MenuCommon::AddDx12Backends(Upscaler upscaler)
{
    RenderUpscalerCombo(API::DX12, upscaler,
                        { Upscaler::XeSS, Upscaler::FSR21, Upscaler::FSR22, Upscaler::FFX, Upscaler::DLSS });
}

void MenuCommon::AddVulkanBackends(Upscaler upscaler)
{
    RenderUpscalerCombo(API::Vulkan, upscaler,
                        { Upscaler::XeSS, Upscaler::FSR21, Upscaler::FSR22, Upscaler::FFX, Upscaler::FSR21_on12,
                          Upscaler::FFX_on12, Upscaler::DLSS, Upscaler::DLSS_on12 });
}

template <HasDefaultValue B> void MenuCommon::AddResourceBarrier(std::string name, CustomOptional<int32_t, B>* value)
{
    const char* states[] = { "AUTO",
                             "COMMON",
                             "VERTEX_AND_CONSTANT_BUFFER",
                             "INDEX_BUFFER",
                             "RENDER_TARGET",
                             "UNORDERED_ACCESS",
                             "DEPTH_WRITE",
                             "DEPTH_READ",
                             "NON_PIXEL_SHADER_RESOURCE",
                             "PIXEL_SHADER_RESOURCE",
                             "STREAM_OUT",
                             "INDIRECT_ARGUMENT",
                             "COPY_DEST",
                             "COPY_SOURCE",
                             "RESOLVE_DEST",
                             "RESOLVE_SOURCE",
                             "RAYTRACING_ACCELERATION_STRUCTURE",
                             "SHADING_RATE_SOURCE",
                             "GENERIC_READ",
                             "ALL_SHADER_RESOURCE",
                             "PRESENT",
                             "PREDICATION",
                             "VIDEO_DECODE_READ",
                             "VIDEO_DECODE_WRITE",
                             "VIDEO_PROCESS_READ",
                             "VIDEO_PROCESS_WRITE",
                             "VIDEO_ENCODE_READ",
                             "VIDEO_ENCODE_WRITE" };
    const int values[] = { -1,  0,   1,     2,      4,      8,      16,      32,       64,   128,
                           256, 512, 1024,  2048,   4096,   8192,   4194304, 16777216, 2755, 192,
                           0,   310, 65536, 131072, 262144, 524288, 2097152, 8388608 };

    int selected = value->value_or(-1);

    const char* selectedName = "";

    for (int n = 0; n < 28; n++)
    {
        if (values[n] == selected)
        {
            selectedName = states[n];
            break;
        }
    }

    if (ImGui::BeginCombo(name.c_str(), selectedName))
    {
        if (ImGui::Selectable(states[0], !value->has_value()))
            value->reset();

        for (int n = 1; n < 28; n++)
        {
            if (ImGui::Selectable(states[n], selected == values[n]))
                *value = values[n];
        }

        ImGui::EndCombo();
    }
}

static uint32_t GetPresetIndex(IFeature* feature, bool dlssd = false)
{
    auto ratio = (float) feature->TargetWidth() / (float) feature->RenderWidth();

    if (!dlssd)
    {
        if (State::Instance().dlssPresetsOverridenByOpti)
        {
            LOG_DEBUG("DLSS Presets overridden by Opti, using Opti preset indices with ratio: {}", ratio);

            if (ratio <= (Config::Instance()->QualityRatio_UltraPerformance.value_or_default() + 0.01f))
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetUltraPerformance.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Performance.value_or_default() + 0.01f))
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetPerformance.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Balanced.value_or_default() + 0.01f))
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetBalanced.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Quality.value_or_default() + 0.01f))
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetQuality.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_UltraQuality.value_or_default() + 0.01f))
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetUltraQuality.value_or_default());
            }
            else
            {
                return Config::Instance()->RenderPresetForAll.value_or(
                    Config::Instance()->RenderPresetDLAA.value_or_default());
            }
        }
        else if (State::Instance().dlssPresetsOverriddenExternally)
        {
            LOG_DEBUG("DLSS Presets overridden externally, using external preset index: {}",
                      State::Instance().dlssRenderPresetExternal);

            return State::Instance().dlssRenderPresetExternal;
        }
        else
        {
            if (ratio <= (Config::Instance()->QualityRatio_UltraPerformance.value_or_default() + 0.01f))
            {
                return State::Instance().dlssRenderPresetUltraPerformance;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Performance.value_or_default() + 0.01f))
            {
                return State::Instance().dlssRenderPresetPerformance;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Balanced.value_or_default() + 0.01f))
            {
                return State::Instance().dlssRenderPresetBalanced;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Quality.value_or_default() + 0.01f))
            {
                return State::Instance().dlssRenderPresetQuality;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_UltraQuality.value_or_default() + 0.01f))
            {
                return State::Instance().dlssRenderPresetUltraQuality;
            }
            else
            {
                return State::Instance().dlssRenderPresetDLAA;
            }
        }
    }
    else
    {
        if (State::Instance().dlssdPresetsOverridenByOpti)
        {
            if (ratio <= (Config::Instance()->QualityRatio_UltraPerformance.value_or_default() + 0.01f))
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetUltraPerformance.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Performance.value_or_default() + 0.01f))
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetPerformance.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Balanced.value_or_default() + 0.01f))
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetBalanced.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Quality.value_or_default() + 0.01f))
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetQuality.value_or_default());
            }
            else if (ratio <= (Config::Instance()->QualityRatio_UltraQuality.value_or_default() + 0.01f))
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetUltraQuality.value_or_default());
            }
            else
            {
                return Config::Instance()->DLSSDRenderPresetForAll.value_or(
                    Config::Instance()->DLSSDRenderPresetDLAA.value_or_default());
            }
        }
        else if (State::Instance().dlssdPresetsOverriddenExternally)
        {
            return State::Instance().dlssdRenderPresetExternal;
        }
        else
        {
            if (ratio <= (Config::Instance()->QualityRatio_UltraPerformance.value_or_default() + 0.01f))
            {
                return State::Instance().dlssdRenderPresetUltraPerformance;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Performance.value_or_default() + 0.01f))
            {
                return State::Instance().dlssdRenderPresetPerformance;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Balanced.value_or_default() + 0.01f))
            {
                return State::Instance().dlssdRenderPresetBalanced;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_Quality.value_or_default() + 0.01f))
            {
                return State::Instance().dlssdRenderPresetQuality;
            }
            else if (ratio <= (Config::Instance()->QualityRatio_UltraQuality.value_or_default() + 0.01f))
            {
                return State::Instance().dlssdRenderPresetUltraQuality;
            }
            else
            {
                return State::Instance().dlssdRenderPresetDLAA;
            }
        }
    }

    return 0;
}

// TODO: disable presets based on the detected DLSS version
template <HasDefaultValue B> void MenuCommon::AddDLSSRenderPreset(std::string name, CustomOptional<uint32_t, B>* value)
{
    // clang-format off
    static const std::vector<MenuOption<uint32_t>> presets = {
        { NVSDK_NGX_DLSS_Hint_Render_Preset_Default, "DEFAULT", 
            "Whatever the game uses" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_A, "PRESET A",
            "Intended for Performance/Balanced/Quality modes.\nAn older variant best suited to combat ghosting...\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_B, "PRESET B",
            "Intended for Ultra Performance mode.\nSimilar to Preset A...\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_C, "PRESET C",
            "Intended for Performance/Balanced/Quality modes.\nGenerally favors current frame information...\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_D, "PRESET D",
            "Default preset for Performance/Balanced/Quality modes;\ngenerally favors image stability.\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_E, "PRESET E",
            "DLSS 3.7+, a better D preset\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_F, "PRESET F",
            "Default preset for Ultra Performance and DLAA modes\nRemoved on recent versions!" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_G, "PRESET G",
            "Unused" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_H_Reserved, "PRESET H",
            "Unused" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_I_Reserved, "PRESET I",
            "Unused" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_J, "PRESET J",
            "Similar to preset K. Preset J might exhibit slightly\nless ghosting...\n1st Gen Transformer" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_K, "PRESET K",
            "Default preset for DLAA/Balanced/Quality modes...\n1st Gen Transformer" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_L, "PRESET L",
            "Default for Ultra Perf mode\n2nd Gen Transformers" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_M, "PRESET M",
            "Default for Perf mode\n2nd Gen Transformer" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_N, "PRESET N",
            "Unused" },
        { NVSDK_NGX_DLSS_Hint_Render_Preset_O, "PRESET O",
            "Unused" },
        { NV_PRESET_LATEST, "Latest",
            "Latest supported by the dll" }
    };
    // clang-format on

    PopulateCombo(name, *value, presets);
}

template <HasDefaultValue B> void MenuCommon::AddDLSSDRenderPreset(std::string name, CustomOptional<uint32_t, B>* value)
{
    // We don't have DLSSD definitions so using raw values
    static const std::vector<MenuOption<uint32_t>> presets = {
        { 0, "DEFAULT", "Whatever the game uses" },
        { 1, "PRESET A", "Preset A\nRemoved on recent versions!" },
        { 2, "PRESET B", "Preset B\nRemoved on recent versions!" },
        { 3, "PRESET C", "Preset C\nRemoved on recent versions!" },
        { 4, "PRESET D", "Default model, Transformer" },
        { 5, "PRESET E", "Latest Transformer model\nMust use if DoF guide is needed" },
        { 6, "PRESET F", "Latest Transformer model\nMust use if DoF guide is needed" },
        { NV_PRESET_LATEST, "Latest", "Latest supported by the dll" }
    };

    PopulateCombo(name, *value, presets);
}

template <typename TStorage, typename T>
void MenuCommon::PopulateCombo(const std::string& name, TStorage& currentValue,
                               const std::vector<MenuOption<T>>& options)
{
    if (options.empty())
        return;

    // Assumes that different types mean that TStorage is std::optional
    T currentVal;
    if constexpr (std::is_same_v<TStorage, T>)
        currentVal = currentValue;
    else
        currentVal = currentValue.value_or(options[0].value);

    // Find the label for the currently selected item
    std::string preview = "Unknown";
    for (const auto& opt : options)
    {
        if (opt.value == currentVal)
        {
            preview = opt.label;
            break;
        }
    }

    if (ImGui::BeginCombo(name.c_str(), preview.c_str()))
    {
        for (const auto& opt : options)
        {
            if (opt.hidden)
                continue;

            if (opt.disabled)
                ImGui::BeginDisabled();

            bool isSelected = (currentVal == opt.value);
            if (ImGui::Selectable(opt.label.c_str(), isSelected))
                currentValue = opt.value;

            // Show tooltip for the individual item if it exists
            if (!opt.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", opt.tooltip.c_str());

            if (opt.disabled)
                ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
}

static UiTargetMode getUiTargetMode()
{
    const auto& state = State::Instance();

    const bool fallback = !Config::Instance()->OverlayMenu.value_or_default();

    if (fallback)
    {
        // We have no reliable swapchain/output color-space information here.
        // Only classify the upscaled working image.
        if (state.currentFeature && state.currentFeature->IsHdr())
            return UiTargetMode::LinearHDR;

        return UiTargetMode::SDR;
    }

    // sRGB target encodes on write, colors need to be linear
    if (state.menuTargetSrgb)
        return UiTargetMode::LinearHDR;

    const auto& output = state.outputColorSpace;

    // If SetColorSpace1 has not provided a known/valid color space,
    // fall back conservatively.
    if (!output.valid)
        return UiTargetMode::SDR;

    switch (output.transfer)
    {
    case ColorTransfer::Linear:
        // scRGB: linear Rec.709 RGB.
        //
        // hdrOutputActive is intentionally NOT required here.
        // A scRGB swapchain is still linear even when the physical output
        // is currently SDR. hdrOutputActive only affects the desired
        // reference-white scaling in toneMapColor().
        if (output.model == ColorModel::RGB && output.primaries == ColorPrimaries::Rec709)
        {
            return UiTargetMode::ScRGB;
        }

        break;

    case ColorTransfer::PQ:
        // Direct PQ UI rendering currently assumes RGB PQ / Rec.2020.
        //
        // Do not treat YCbCr PQ as an RGB render target.
        if (output.model == ColorModel::RGB && output.primaries == ColorPrimaries::Rec2020)
        {
            return UiTargetMode::PQ;
        }

        break;

    case ColorTransfer::HLG:
        // Current HLG UI path assumes an RGB render target.
        //
        // DXGI HLG modes are commonly YCbCr, so reject unsupported
        // combinations rather than applying an RGB HLG transform blindly.
        if (output.model == ColorModel::RGB && output.primaries == ColorPrimaries::Rec2020)
        {
            return UiTargetMode::HLG;
        }

        break;

    case ColorTransfer::SRGB:
        return UiTargetMode::SDR;

    case ColorTransfer::Unknown:
    default:
        break;
    }

    // Unsupported model / primaries / transfer combination.
    return UiTargetMode::SDR;
}

static float srgbToLinear(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);

    if (x <= 0.04045f)
        return x / 12.92f;

    return std::pow((x + 0.055f) / 1.055f, 2.4f);
}

static float linearToPQ(float nits)
{
    // SMPTE ST.2084
    constexpr float m1 = 2610.0f / 16384.0f;
    constexpr float m2 = 2523.0f / 32.0f;
    constexpr float c1 = 3424.0f / 4096.0f;
    constexpr float c2 = 2413.0f / 128.0f;
    constexpr float c3 = 2392.0f / 128.0f;

    const float y = std::clamp(nits / 10000.0f, 0.0f, 1.0f);
    const float ym1 = std::pow(y, m1);

    return std::pow((c1 + c2 * ym1) / (1.0f + c3 * ym1), m2);
}

static float linearToHLG(float x)
{
    // BT.2100 HLG OETF
    constexpr float a = 0.17883277f;
    constexpr float b = 0.28466892f;
    constexpr float c = 0.55991073f;

    x = std::max(x, 0.0f);

    if (x <= (1.0f / 12.0f))
        return std::sqrt(3.0f * x);

    return a * std::log(12.0f * x - b) + c;
}

static ImVec4 linear709To2020(float r, float g, float b)
{
    return ImVec4(0.6274040f * r + 0.3292820f * g + 0.0433136f * b, 0.0690970f * r + 0.9195400f * g + 0.0113612f * b,
                  0.0163916f * r + 0.0880132f * g + 0.8955950f * b, 0.0f);
}

static ImVec4 legacyHdrToneMap(const ImVec4& color)
{
    constexpr float exposure = 1.0f;
    constexpr float strength = 1.0f;

    const float peak = std::max(color.x, std::max(color.y, color.z));

    if (peak <= 0.0f)
        return color;

    const float exposedPeak = peak * exposure;
    const float mappedPeak = exposedPeak / (1.0f + exposedPeak);

    const float reinhardScale = mappedPeak / peak;
    const float scale = 1.0f + (reinhardScale - 1.0f) * strength;

    return ImVec4(color.x * scale, color.y * scale, color.z * scale, color.w);
}

static ImVec4 toneMapColor(const ImVec4& color);

// Status colors shared by the whole menu
static ImVec4 StatusOk() { return toneMapColor(ImVec4(0.35f, 0.85f, 0.45f, 1.f)); }
static ImVec4 StatusWarn() { return toneMapColor(ImVec4(1.f, 0.8f, 0.f, 1.f)); }
static ImVec4 StatusError() { return toneMapColor(ImVec4(1.f, 0.f, 0.f, 1.f)); }

static ImVec4 toneMapColor(const ImVec4& color)
{
    const auto mode = getUiTargetMode();

    switch (mode)
    {
    case UiTargetMode::SDR:
        return color;

    case UiTargetMode::LinearHDR:
        return ImVec4(srgbToLinear(color.x), srgbToLinear(color.y), srgbToLinear(color.z), color.w);

    case UiTargetMode::ScRGB:
    {
        constexpr float scRgbReferenceWhiteNits = 80.0f;
        constexpr float hdrUiWhiteNits = 203.0f;

        const float uiWhiteNits = State::Instance().hdrOutputActive ? hdrUiWhiteNits : scRgbReferenceWhiteNits;

        const float scale = uiWhiteNits / scRgbReferenceWhiteNits;

        return ImVec4(srgbToLinear(color.x) * scale, srgbToLinear(color.y) * scale, srgbToLinear(color.z) * scale,
                      color.w);
    }

    case UiTargetMode::PQ:
        // Direct ImGui rendering into a nonlinear PQ target.
        //
        // Proper PQ encoding of vertex colors produces incorrect results
        // with the standard ImGui alpha blend state because blending then
        // happens in PQ space.
        //
        // Keep the known-good legacy compression until PQ rendering is
        // moved to a linear intermediate/composite pass.
        return legacyHdrToneMap(color);

    case UiTargetMode::HLG:
        // Same fundamental nonlinear-blending problem as PQ.
        // Conservative compatibility behavior for now.
        return legacyHdrToneMap(color);

    default:
        return color;
    }
}

static void MenuHdrCheck()
{
    if (!_hdrTonemapApplied)
    {
        ImGuiStyle& style = ImGui::GetStyle();
        const auto mode = getUiTargetMode();

        LOG_INFO("Output HDR: {}, UI Mode: {}", State::Instance().hdrOutputActive, magic_enum::enum_name(mode));

        CopyMemory(SdrColors, style.Colors, sizeof(style.Colors));

        // Apply tone mapping to the ImGui style
        for (int i = 0; i < ImGuiCol_COUNT; ++i)
        {
            ImVec4 color = style.Colors[i];
            style.Colors[i] = toneMapColor(color);
        }

        _hdrTonemapApplied = true;
    }
}

static float MenuResolutionScale(const ImGuiIO& io)
{
    if (Config::Instance()->MenuScale.has_value())
        return Config::Instance()->MenuScale.value();

    // Calculate menu scale according to display resolution
    float y = State::Instance().screenHeight;

    if (io.DisplaySize.y != 0)
        y = (float) io.DisplaySize.y;

    // 1000p is minimum for 1.0 menu ratio
    float result = (float) ((int) (y / 108.0f)) / 10.0f;

    result = std::round(result * 10.0f) / 10.0f;

    if (result < 0.5f)
        result = 0.5f;

    if (result > 2.0f)
        result = 2.0f;

    return result;
}

inline static std::string GetSourceString(UINT source)
{
    switch (source)
    {
    case 1:
        return "RTV";
    case 2:
        return "SRV";
    case 4:
        return "UAV";
    case 8:
        return "OM";
    case 16:
        return "Ups";
    case 32:
        return "SCR";
    case 64:
        return "SGR";
    case 128:
        return "OMUAV";
    default:
        return std::format("{}", source);
    }
}

inline static std::string GetDispatchString(UINT source)
{
    switch (source)
    {
    case 0:
        return "-";
    case 512:
        return "DI";
    case 1024:
        return "DII";
    case 256:
        return "Disp";
    default:
        return std::format("{}", source);
    }
}

namespace
{
constexpr ImVec4 MockHex(unsigned rgb, float a = 1.0f)
{
    return ImVec4(float((rgb >> 16) & 0xFF) / 255.0f, float((rgb >> 8) & 0xFF) / 255.0f, float(rgb & 0xFF) / 255.0f, a);
}

constexpr ImVec4 kGnuPalette[] = {
    MockHex(0xe6e4df), // Text
    MockHex(0x8d8a84), // Dim
    MockHex(0x7d7a74), // Tag
    MockHex(0x2ecc71), // Section (GNU Emerald)
    MockHex(0x1b382b), // Rule (Dark Emerald border)
    MockHex(0x23272e), // Frame
    MockHex(0x2c313c), // FrameHovered
    MockHex(0x353b47), // FrameActive
    MockHex(0x1b7a4b), // Fill (Progress track fill)
    MockHex(0x27ae60), // FillActive (Hovered / Dragged fill)
    MockHex(0xdddddd), // Value
    MockHex(0x606870), // CheckOutline
    MockHex(0x2ecc71), // CheckOn (Ticked checkbox / Active underline)
    MockHex(0x2d5a3f), // ButtonBorder
    MockHex(0x27ae60), // Selected
    MockHex(0xffffff), // White
};
static_assert(std::size(kGnuPalette) == static_cast<size_t>(MenuColor::Count), "one palette entry per MenuColor");

constexpr float kMenuFontPx = 14.0f;
constexpr float kBitmapFontPx = 13.0f;
constexpr float kMenuWidthPx = 750.0f;
constexpr float kMenuMaxHeightPx = 960.0f;

inline float WholePx(float v) { return ImFloor(v + 0.5f); }

static int pendingMenuTab = -1;

struct MainMenuTheme
{
    int colors = 0;
    int vars = 0;

    void Color(ImGuiCol idx, const ImVec4& c)
    {
        ImGui::PushStyleColor(idx, toneMapColor(c));
        ++colors;
    }
    void Var(ImGuiStyleVar idx, float v)
    {
        ImGui::PushStyleVar(idx, v);
        ++vars;
    }
    void Var(ImGuiStyleVar idx, const ImVec2& v)
    {
        ImGui::PushStyleVar(idx, v);
        ++vars;
    }

    void Push(float s, float fontPx)
    {
        const float frameH = WholePx(18.0f * s);
        Var(ImGuiStyleVar_WindowPadding, ImVec2(WholePx(15.0f * s), WholePx(11.0f * s)));
        Var(ImGuiStyleVar_WindowRounding, WholePx(10.0f * s));
        Var(ImGuiStyleVar_WindowBorderSize, 1.0f);
        Var(ImGuiStyleVar_WindowTitleAlign, ImVec2(0.0f, 0.5f));
        Var(ImGuiStyleVar_ChildRounding, 0.0f);
        Var(ImGuiStyleVar_ChildBorderSize, 0.0f);
        Var(ImGuiStyleVar_PopupRounding, WholePx(4.0f * s));
        Var(ImGuiStyleVar_PopupBorderSize, 1.0f);
        Var(ImGuiStyleVar_FramePadding, ImVec2(WholePx(8.0f * s), ImMax((frameH - fontPx) * 0.5f, 0.0f)));
        Var(ImGuiStyleVar_FrameRounding, WholePx(3.0f * s));
        Var(ImGuiStyleVar_FrameBorderSize, 0.0f);
        Var(ImGuiStyleVar_ItemSpacing, ImVec2(WholePx(8.0f * s), WholePx(24.0f * s) - frameH));
        Var(ImGuiStyleVar_ItemInnerSpacing, ImVec2(WholePx(8.0f * s), WholePx(4.0f * s)));
        Var(ImGuiStyleVar_IndentSpacing, WholePx(22.0f * s));
        Var(ImGuiStyleVar_CellPadding, ImVec2(WholePx(6.0f * s), WholePx(3.0f * s)));
        Var(ImGuiStyleVar_ScrollbarSize, WholePx(10.0f * s));
        Var(ImGuiStyleVar_ScrollbarRounding, WholePx(3.0f * s));
        Var(ImGuiStyleVar_GrabMinSize, WholePx(10.0f * s));
        Var(ImGuiStyleVar_GrabRounding, WholePx(3.0f * s));
        Var(ImGuiStyleVar_TabRounding, 0.0f);
        Var(ImGuiStyleVar_TabBorderSize, 0.0f);
        Var(ImGuiStyleVar_TabBarBorderSize, 0.0f);
        Var(ImGuiStyleVar_TabBarOverlineSize, 0.0f);
        Var(ImGuiStyleVar_DisabledAlpha, 0.45f);
        Var(ImGuiStyleVar_SeparatorTextBorderSize, 1.0f);

        if (Config::Instance()->LightTheme.value_or_default())
            return;

        const auto P = [](MenuColor c) { return MenuCommon::ThemeColor(c); };
        const float bgAlpha = Config::Instance()->MenuBGColorA.value_or_default();
        const ImVec4 none(0.0f, 0.0f, 0.0f, 0.0f);
        Color(ImGuiCol_Text, P(MenuColor::Text));
        Color(ImGuiCol_TextDisabled, P(MenuColor::Dim));
        Color(ImGuiCol_WindowBg, MockHex(0x14171c, bgAlpha));
        Color(ImGuiCol_ChildBg, none);
        Color(ImGuiCol_PopupBg, MockHex(0x1a1e24, 0.98f));
        Color(ImGuiCol_Border, P(MenuColor::Rule));
        Color(ImGuiCol_BorderShadow, none);
        Color(ImGuiCol_FrameBg, P(MenuColor::Frame));
        Color(ImGuiCol_FrameBgHovered, P(MenuColor::FrameHovered));
        Color(ImGuiCol_FrameBgActive, P(MenuColor::FrameActive));
        Color(ImGuiCol_TitleBg, P(MenuColor::Selected));
        Color(ImGuiCol_TitleBgActive, P(MenuColor::Selected));
        Color(ImGuiCol_TitleBgCollapsed, P(MenuColor::Selected));
        Color(ImGuiCol_ScrollbarBg, none);
        Color(ImGuiCol_ScrollbarGrab, P(MenuColor::FrameHovered));
        Color(ImGuiCol_ScrollbarGrabHovered, MockHex(0x3a3a40));
        Color(ImGuiCol_ScrollbarGrabActive, P(MenuColor::Selected));
        Color(ImGuiCol_CheckMark, P(MenuColor::CheckOn));
        Color(ImGuiCol_SliderGrab, P(MenuColor::Fill));
        Color(ImGuiCol_SliderGrabActive, P(MenuColor::FillActive));
        Color(ImGuiCol_Button, P(MenuColor::Frame));
        Color(ImGuiCol_ButtonHovered, P(MenuColor::FrameHovered));
        Color(ImGuiCol_ButtonActive, P(MenuColor::Selected));
        Color(ImGuiCol_Header, P(MenuColor::Rule));
        Color(ImGuiCol_HeaderHovered, MockHex(0x2a2a2f));
        Color(ImGuiCol_HeaderActive, P(MenuColor::Rule));
        Color(ImGuiCol_Separator, P(MenuColor::Rule));
        Color(ImGuiCol_SeparatorHovered, P(MenuColor::Rule));
        Color(ImGuiCol_SeparatorActive, P(MenuColor::Rule));
        Color(ImGuiCol_Tab, none);
        Color(ImGuiCol_TabHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.04f));
        Color(ImGuiCol_TabSelected, none);
        Color(ImGuiCol_TabSelectedOverline, none);
        Color(ImGuiCol_TabDimmed, none);
        Color(ImGuiCol_TabDimmedSelected, none);
        Color(ImGuiCol_TabDimmedSelectedOverline, none);
        Color(ImGuiCol_TableBorderStrong, P(MenuColor::Rule));
        Color(ImGuiCol_TableBorderLight, P(MenuColor::Rule));
        Color(ImGuiCol_TableHeaderBg, P(MenuColor::Frame));
    }

    void Pop()
    {
        ImGui::PopStyleColor(colors);
        ImGui::PopStyleVar(vars);
        colors = vars = 0;
    }
};
} // namespace

void MenuCommon::RequestTab(MenuTab tab)
{
    pendingMenuTab = static_cast<int>(tab);
}

ImVec4 MenuCommon::ThemeColor(MenuColor c)
{
    const int i = std::clamp(static_cast<int>(c), 0, static_cast<int>(MenuColor::Count) - 1);
    auto config = Config::Instance();
    if (config->LightTheme.value_or_default())
    {
        switch (c)
        {
        case MenuColor::Dim:
        case MenuColor::Tag:
        case MenuColor::CheckOutline:
            return ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        case MenuColor::Section:
        case MenuColor::CheckOn:
            return ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
        case MenuColor::Rule:
        case MenuColor::ButtonBorder:
            return ImGui::GetStyleColorVec4(ImGuiCol_Separator);
        case MenuColor::Frame:
            return ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
        case MenuColor::FrameHovered:
            return ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered);
        case MenuColor::FrameActive:
            return ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
        case MenuColor::Fill:
            return ImGui::GetStyleColorVec4(ImGuiCol_SliderGrab);
        case MenuColor::FillActive:
        case MenuColor::Selected:
            return ImGui::GetStyleColorVec4(ImGuiCol_SliderGrabActive);
        default:
            return ImGui::GetStyleColorVec4(ImGuiCol_Text);
        }
    }

    if (config->MenuAccentColorR.has_value() || config->MenuAccentColorG.has_value() || config->MenuAccentColorB.has_value())
    {
        ImVec4 accent(config->MenuAccentColorR.value_or(0.18f),
                      config->MenuAccentColorG.value_or(0.80f),
                      config->MenuAccentColorB.value_or(0.44f), 1.0f);
        if (c == MenuColor::Section || c == MenuColor::CheckOn || c == MenuColor::FillActive || c == MenuColor::Selected)
            return toneMapColor(accent);
        if (c == MenuColor::Fill || c == MenuColor::ButtonBorder)
            return toneMapColor(ImVec4(accent.x * 0.65f, accent.y * 0.65f, accent.z * 0.65f, 1.0f));
        if (c == MenuColor::Rule)
            return toneMapColor(ImVec4(accent.x * 0.35f, accent.y * 0.35f, accent.z * 0.35f, 1.0f));
    }
    return toneMapColor(kGnuPalette[i]);
}

ImU32 MenuCommon::ThemeColorU32(MenuColor c) { return ImGui::GetColorU32(ThemeColor(c)); }

float MenuCommon::MockPx()
{
    return ImGui::GetFontSize() / (Config::Instance()->UseHQFont.value_or_default() ? kMenuFontPx : kBitmapFontPx);
}

void MenuCommon::ApplyThemeStyle()
{
    if (ImGui::GetCurrentContext() == nullptr)
        return;

    ImGuiStyle& style = ImGui::GetStyle();

    auto conf = Config::Instance();
    bool lightTheme = conf->LightTheme.value_or_default();

    style.WindowRounding = conf->MenuRounding.value_or_default();
    style.ChildRounding = 2.0f;
    style.FrameRounding = 2.0f;
    style.PopupRounding = 2.0f;
    style.ScrollbarRounding = 2.0f;
    style.GrabRounding = 2.0f;
    style.TabRounding = 2.0f;

    style.WindowBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;

    style.FrameBorderSize = lightTheme ? 1.0f : 0.0f;
    style.TabBorderSize = lightTheme ? 1.0f : 0.0f;

    style.ScrollbarSize = 10.0f;
    style.GrabMinSize = 10.0f;

    auto Clamp01 = [](float v) { return std::max(0.0f, std::min(v, 1.0f)); };

    auto Mix = [](const ImVec4& a, const ImVec4& b, float t, float alpha = 1.0f)
    { return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, alpha); };

    auto Luminance = [](const ImVec4& c) { return c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f; };

    auto Saturate = [&](const ImVec4& color, float amount)
    {
        float lum = Luminance(color);

        return ImVec4(Clamp01(lum + (color.x - lum) * amount), Clamp01(lum + (color.y - lum) * amount),
                      Clamp01(lum + (color.z - lum) * amount), color.w);
    };

    ImVec4 accent = ImVec4(conf->MenuAccentColorR.value_or_default(), conf->MenuAccentColorG.value_or_default(),
                           conf->MenuAccentColorB.value_or_default(), 1.0f);

    ImVec4 bgAccent = ImVec4(conf->MenuBGColorR.value_or_default(), conf->MenuBGColorG.value_or_default(),
                             conf->MenuBGColorB.value_or_default(), 1.0f);

    float luminance = Luminance(accent);

    const ImVec4 bgDark = lightTheme ? ImVec4(0.80f, 0.82f, 0.86f, 1.00f) : ImVec4(0.09f, 0.09f, 0.10f, 1.00f);
    const ImVec4 bgMid = lightTheme ? ImVec4(0.89f, 0.91f, 0.95f, 1.00f) : ImVec4(0.11f, 0.11f, 0.12f, 1.00f);
    const ImVec4 bgLight = lightTheme ? ImVec4(0.96f, 0.97f, 0.99f, 1.00f) : ImVec4(0.14f, 0.14f, 0.15f, 1.00f);

    const ImVec4 textPrimary = lightTheme ? ImVec4(0.05f, 0.06f, 0.08f, 1.00f) : ImVec4(0.90f, 0.93f, 0.95f, 1.00f);
    const ImVec4 textDim = lightTheme ? ImVec4(0.22f, 0.25f, 0.31f, 1.00f) : ImVec4(0.54f, 0.58f, 0.62f, 1.00f);

    const ImVec4 borderCol = lightTheme ? ImVec4(0.35f, 0.40f, 0.50f, 1.00f) : ImVec4(0.24f, 0.24f, 0.26f, 1.00f);
    const ImVec4 dimBg = lightTheme ? ImVec4(0.30f, 0.33f, 0.38f, 0.20f) : ImVec4(0.09f, 0.10f, 0.13f, 0.20f);
    const ImVec4 modalDimBg = lightTheme ? ImVec4(0.22f, 0.24f, 0.28f, 0.55f) : ImVec4(0.04f, 0.04f, 0.07f, 0.55f);

    // MenuBGColor: only background/surface tint.
    auto BgTint = [&](const ImVec4& base, float strength = 1.0f, float alpha = 1.0f)
    {
        float t = lightTheme ? (0.180f * strength) : (0.120f * strength);
        return Mix(base, bgAccent, t, alpha);
    };

    // MenuAccentColor: all visible interactive accent colors.
    auto AccentSoft = [&](float alpha = 1.0f)
    { return lightTheme ? Mix(bgLight, accent, 0.14f, alpha) : Mix(bgDark, accent, 0.32f, alpha); };

    auto AccentMed = [&](float alpha = 1.0f)
    { return lightTheme ? Mix(bgLight, accent, 0.42f, alpha) : Mix(bgDark, accent, 0.55f, alpha); };

    auto AccentStrong = [&](float alpha = 1.0f) { return ImVec4(accent.x, accent.y, accent.z, alpha); };

    const ImVec4 bgTitle = AccentSoft();

    auto SurfaceHover = [&](float alpha = 1.0f)
    { return lightTheme ? Mix(bgLight, accent, 0.12f, alpha) : Mix(bgLight, accent, 0.18f, alpha); };

    auto SurfaceActive = [&](float alpha = 1.0f)
    { return lightTheme ? Mix(bgLight, accent, 0.20f, alpha) : Mix(bgLight, accent, 0.28f, alpha); };

    auto TitleActive = [&](float alpha = 1.0f)
    { return lightTheme ? Mix(bgTitle, accent, 0.18f, alpha) : Mix(bgTitle, accent, 0.16f, alpha); };

    auto PlotAccent = [&](float alpha = 1.0f)
    {
        if (lightTheme)
        {
            // Darken slightly for contrast on light bg — no channel floors
            return Mix(accent, ImVec4(0.00f, 0.00f, 0.00f, 1.00f), 0.20f, alpha);
        }

        // Brighten slightly for visibility on dark bg — no channel floors
        return Mix(accent, ImVec4(1.00f, 1.00f, 1.00f, 1.00f), 0.35f, alpha);
    };

    auto PlotAccentHovered = [&](float alpha = 1.0f)
    {
        if (lightTheme)
        {
            return Mix(PlotAccent(alpha), ImVec4(0.00f, 0.00f, 0.00f, 1.00f), 0.15f, alpha);
        }

        return Mix(PlotAccent(alpha), ImVec4(1.00f, 1.00f, 1.00f, 1.00f), 0.25f, alpha);
    };

    auto AccentReadable = [&](float alpha = 1.0f)
    {
        // Apply saturation boost and luminance correction only here,
        // so AccentStrong / AccentMed / AccentSoft stay true to the user's pick.
        ImVec4 a = Saturate(accent, lightTheme ? 1.35f : 1.25f);
        float lum = Luminance(a);

        if (lightTheme && lum > 0.72f)
            a = Mix(a, ImVec4(0.0f, 0.0f, 0.0f, 1.0f), 0.35f, 1.0f);

        if (!lightTheme && lum < 0.25f)
            a = Mix(a, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 0.30f, 1.0f);

        return ImVec4(a.x, a.y, a.z, alpha);
    };

    ImVec4* c = ImGui::GetStyle().Colors;

    float minAlpha = Config::Instance()->MenuBGColorA.value_or_default() >= 0.5f
                         ? Config::Instance()->MenuBGColorA.value_or_default()
                         : 0.5f;

    c[ImGuiCol_Text] = textPrimary;
    c[ImGuiCol_TextDisabled] = textDim;
    c[ImGuiCol_TextLink] = AccentReadable();

    // MenuBGColor only.
    c[ImGuiCol_WindowBg] = BgTint(bgDark, 1.00f, Config::Instance()->MenuBGColorA.value_or_default());
    c[ImGuiCol_ChildBg] = BgTint(bgMid, 1.10f, minAlpha + 0.1f);
    c[ImGuiCol_PopupBg] =
        lightTheme ? BgTint(bgLight, 0.90f) : BgTint(ImVec4(0.09f, 0.10f, 0.13f, 0.97f), 0.90f, 0.97f);
    c[ImGuiCol_MenuBarBg] = BgTint(bgDark, 0.85f);
    c[ImGuiCol_DockingEmptyBg] = BgTint(bgDark, 0.75f);

    c[ImGuiCol_Border] = borderCol;
    c[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

    // Neutral background, not MenuBGColor.
    c[ImGuiCol_FrameBg] = BgTint(bgLight, 0.50f, minAlpha + 0.15f);
    c[ImGuiCol_FrameBgHovered] = SurfaceHover();
    c[ImGuiCol_FrameBgActive] = SurfaceActive();

    c[ImGuiCol_TitleBg] = BgTint(bgTitle, 0.40f);
    c[ImGuiCol_TitleBgActive] = TitleActive();
    c[ImGuiCol_TitleBgCollapsed] = ImVec4(bgTitle.x, bgTitle.y, bgTitle.z, 0.75f);

    c[ImGuiCol_ScrollbarBg] = BgTint(bgDark, 0.60f, minAlpha + 0.2f);
    c[ImGuiCol_ScrollbarGrab] = AccentSoft();
    c[ImGuiCol_ScrollbarGrabHovered] = AccentMed();
    c[ImGuiCol_ScrollbarGrabActive] = AccentStrong();

    c[ImGuiCol_CheckMark] = AccentReadable();
    c[ImGuiCol_SliderGrab] = AccentMed();
    c[ImGuiCol_SliderGrabActive] = AccentReadable();
    c[ImGuiCol_InputTextCursor] = AccentReadable();

    c[ImGuiCol_Button] = AccentSoft();
    c[ImGuiCol_ButtonHovered] = AccentMed();
    c[ImGuiCol_ButtonActive] = AccentStrong();

    c[ImGuiCol_Header] = AccentSoft(0.90f);
    c[ImGuiCol_HeaderHovered] = AccentMed(0.95f);
    c[ImGuiCol_HeaderActive] = AccentStrong();

    c[ImGuiCol_Separator] = borderCol;
    c[ImGuiCol_SeparatorHovered] = AccentMed(0.85f);
    c[ImGuiCol_SeparatorActive] = AccentStrong();

    c[ImGuiCol_ResizeGrip] = AccentSoft(0.30f);
    c[ImGuiCol_ResizeGripHovered] = AccentStrong(0.70f);
    c[ImGuiCol_ResizeGripActive] = AccentStrong(0.95f);

    c[ImGuiCol_Tab] = BgTint(bgDark, 0.60f);
    c[ImGuiCol_TabHovered] = AccentMed(0.85f);
    c[ImGuiCol_TabSelected] = AccentMed();
    c[ImGuiCol_TabSelectedOverline] = AccentStrong();
    c[ImGuiCol_TabDimmed] = BgTint(bgDark, 0.60f);
    c[ImGuiCol_TabDimmedSelected] = AccentSoft(0.75f);
    c[ImGuiCol_TabDimmedSelectedOverline] = borderCol;

    c[ImGuiCol_DockingPreview] = AccentStrong(0.70f);

    c[ImGuiCol_PlotLines] = PlotAccent();
    c[ImGuiCol_PlotLinesHovered] = PlotAccentHovered();
    c[ImGuiCol_PlotHistogram] = PlotAccent(0.85f);
    c[ImGuiCol_PlotHistogramHovered] = PlotAccentHovered();

    c[ImGuiCol_TableHeaderBg] = BgTint(bgMid, 0.80f, minAlpha + 0.25f);
    c[ImGuiCol_TableBorderStrong] = borderCol;
    c[ImGuiCol_TableBorderLight] = lightTheme ? ImVec4(0.68f, 0.72f, 0.80f, 1.00f) : AccentSoft();
    c[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = lightTheme ? ImVec4(0.00f, 0.00f, 0.00f, 0.045f) : ImVec4(1.00f, 1.00f, 1.00f, 0.03f);

    c[ImGuiCol_TreeLines] = borderCol;
    c[ImGuiCol_TextSelectedBg] = AccentMed(0.38f);
    c[ImGuiCol_DragDropTarget] = AccentStrong(0.90f);
    c[ImGuiCol_NavCursor] = AccentReadable();
    c[ImGuiCol_NavWindowingHighlight] = AccentStrong(0.70f);
    c[ImGuiCol_NavWindowingDimBg] = dimBg;
    c[ImGuiCol_ModalWindowDimBg] = modalDimBg;

    _hdrTonemapApplied = false;
    MenuHdrCheck();
}

static double lastTime = 0.0;
static double lastFrameTime = 0.0;
static UINT64 uwpTargetFrame = 0;

void MenuCommon::Present()
{
    _frameCount++;

    auto now = Util::MillisecondsNow();

    if (lastTime > 0.0)
        lastFrameTime = now - lastTime;

    lastTime = now;

    if (_handle != nullptr)
        UpdateManualInput(_handle);
}

static PresentRateMeter fgOutputPresentRate;

// Streamline can present real and generated frames from different threads.
// Measure the actual output-present cadence, not the number of presents
// observed between two (independently paced) menu frames.
void MenuCommon::FGOutputPresent() { fgOutputPresentRate.Present(Util::MillisecondsNow()); }

void MenuCommon::FGOutputPresents(bool presents) { fgOutputPresentRate.SetEnabled(presents); }

struct VersionCheckStatus
{
    bool completed = false;
    bool updateAvailable = false;
    std::string latestTag;
    std::string latestUrl;
    std::string error;
};

struct MenuCommon::RenderMenuContext
{
    State& state;
    decltype(Config::Instance()) config;
    ImGuiIO& io;
    IFeature* currentFeature = nullptr;

    double now = 0.0;
    double frameTime = 0.0;
    double frameRate = 0.0;
    // Current Vulkan FG output rate, kept separate from the long-term history.
    double fgOutputFrameTimeMs = 0.0;
    float menuResScale = 1.0f;
    float fpsScale = 1.0f;
    float averageFrameTime = 0.0f;
    float averageUpscalerFT = 0.0f;

    bool frameTimesCalculated = false;
    bool newFrame = false;

    VersionCheckStatus versionStatus;
    std::string currentVersionText;

    // Cached when the menu is visible and shared by RenderMainMenuWindow section helpers.
    std::unique_ptr<std::decay_t<decltype(IdentifyGpu::getPrimaryGpu())>> primaryGpu;
};

std::unique_ptr<MenuCommon::RenderMenuContext> MenuCommon::_preparedMenuCtx {};

static std::string splashMessage;

void MenuCommon::UpdateRenderTiming(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& now = ctx.now;
    auto& frameTime = ctx.frameTime;
    auto& frameRate = ctx.frameRate;

    if (config->OverlayMenu.value_or_default())
    {
        _frameCount++;

        // FPS & frame time calculation
        if (lastTime > 0.0)
        {
            frameTime = now - lastTime;
            frameRate = 1000.0 / frameTime;
        }

        lastTime = now;

        if (_handle != nullptr)
            UpdateManualInput(_handle);
    }
    else
    {
        if (state.activeFgInput == FGInput::NoFG || state.activeFgOutput == FGOutput::NoFG)
            MenuCommon::Present();

        frameTime = lastFrameTime;
        frameRate = 1000.0 / frameTime;
    }

    ctx.fgOutputFrameTimeMs = fgOutputPresentRate.FrameTime(now);
    if (ctx.fgOutputFrameTimeMs > 0.0)
    {
        frameTime = ctx.fgOutputFrameTimeMs;
        frameRate = 1000.0 / frameTime;
    }

    state.frameTimes.pop_front();
    state.frameTimes.push_back(frameTime);
}

void MenuCommon::UpdateMenuInputMode(RenderMenuContext& ctx)
{
    auto& io = ctx.io;

    // Moved here to prevent gamepad key replay
    if (_isVisible)
    {
        if (hasGamepad)
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;

        io.ConfigFlags = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    }
    else
    {
        capturingKey = false;
        hasGamepad = (io.BackendFlags & ImGuiBackendFlags_HasGamepad) != 0;
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
        io.ConfigFlags = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoKeyboard;
    }
}

void MenuCommon::HandleMenuShortcuts(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& io = ctx.io;

    // Handle Inputs
    {
        if (inputFG)
        {
            inputFG = false;

            // DLSSG via Nvngx - activeFgOutput is NoFG, game's DLSSG is controlled by Override DLSSG Ratio
            if (state.activeFgInput == FGInput::NvngxFG)
            {
                if (state.dlssgMfgMax.has_value() && state.dlssgMfgMax.value() >= 1)
                {
                    auto& ratio = config->FGDLSSGOverrideInterpolationCount;
                    if (ratio.has_value() && ratio.value() == 0)
                    {
                        // Off by the override, go back to what it was
                        if (fgHotkeySavedOverride > 0)
                            ratio = fgHotkeySavedOverride;
                        else
                            ratio.reset();
                        LOG_DEBUG("FG toggle key pressed, DLSSG ratio override back to {}",
                                  ratio.has_value() ? std::to_string(ratio.value()) : std::string("Default"));
                    }
                    else
                    {
                        fgHotkeySavedOverride = ratio.has_value() ? ratio.value() : -1;
                        ratio = 0;
                        LOG_DEBUG("FG toggle key pressed, turning DLSSG off with the ratio override");
                    }
                    StreamlineHooks::updateDlssgOptions();
                }
                else
                {
                    LOG_DEBUG("FG toggle key pressed, DLSSG ratio override isn't available yet");
                }
            }

            else if (state.activeFgInput != FGInput::NoFG && state.activeFgOutput != FGOutput::NoFG &&
                     (state.FGSwapchainExists() || state.activeFgInput == FGInput::NvngxFG))
            {
                if (fgHotkeyLeftDefault)
                {
                    // Second press goes back to following the game
                    fgHotkeyLeftDefault = false;
                    config->FGEnabled = std::optional<bool> {};
                    LOG_DEBUG("FG toggle key pressed, following the game again");
                }
                else if (config->FGFollowsGame())
                {
                    // Volatile so the ini keeps auto
                    fgHotkeyLeftDefault = true;
                    config->FGEnabled.set_volatile_value(!config->IsFGEnabled());
                    LOG_DEBUG("FG toggle key pressed, overriding the game with {}", config->FGEnabled.value());
                }
                else
                {
                    config->FGEnabled = !config->IsFGEnabled();
                    LOG_DEBUG("FG toggle key pressed, setting FGEnabled to {}", config->FGEnabled.value());
                }

                if (config->IsFGEnabled())
                    state.fgChanged = true;
                else
                    state.xefgDynamicCapFps = 0.0f;
            }
        }

        if (inputFps)
        {
            inputFps = false;
            config->ShowFps = !config->ShowFps.value_or_default();
        }

        if (inputFpsCycle && config->ShowFps.value_or_default())
            config->FpsOverlayType = (FpsOverlay) ((config->FpsOverlayType.value_or_default() + 1) % FpsOverlay_COUNT);

        if (inputMenu)
        {
            inputMenu = false;
            static MenuInput::ToggleGate menuToggleGate;
            if (!menuToggleGate.Accept(static_cast<uint64_t>(Util::MillisecondsNow()), 300))
                return;

            _isVisible = !_isVisible;

            LOG_DEBUG("Menu key pressed, {0}", _isVisible ? "opening ImGui" : "closing ImGui");

            if (_isVisible)
            {
                io.ClearEventsQueue();
                io.ClearInputKeys();
                io.ClearInputMouse();

                OptiInput::ResetMenuInputTransientState();

                ApplyThemeStyle();

                refreshRate = Util::GetActiveRefreshRate(_handle);
                // Keep the slider maxes current on the display the game moved to; also catch a first
                // query that failed before the swapchain existed
                if (refreshRate <= 0)
                    refreshRate = Util::GetActiveRefreshRate(state.currentSwapchainDesc.OutputWindow);

                auto optiPath = std::filesystem::path(Config::Instance()->MainDllPath.value());
                state.artursFgFileAvailable = enablerExists.Get(optiPath / L"dlss-enabler-headless.dll");
                state.nukemsFgFileAvailable = nukemsExists.Get(optiPath / L"dlssg_to_fsr3_amd_is_better.dll");

                if (State::Instance().currentFeature != nullptr)
                {
                    auto upscalerType = State::Instance().currentFeature->GetUpscalerType();

                    if (upscalerType == Upscaler::DLSSD)
                        comboPreset = config->DLSSDRenderPresetForAll.value_or_default();
                    else if (upscalerType == Upscaler::DLSS || upscalerType == Upscaler::DLSS_on12)
                        comboPreset = config->RenderPresetForAll.value_or_default();
                }
            }
            else
            {
                ImGui::CloseCurrentPopup();

                _showMipmapCalcWindow = false;
                _showHudlessWindow = false;
            }

            io.MouseDrawCursor = _isVisible;
            io.WantCaptureKeyboard = _isVisible;
            io.WantCaptureMouse = _isVisible;
        }

        inputFpsCycle = false;
    }
}

void MenuCommon::UpdateVersionAndStartupNotifications(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& now = ctx.now;
    auto& versionStatus = ctx.versionStatus;

    constexpr double splashTime = 7000.0;
    constexpr int updateNoticeTime = 10000;

    // Version check state is copied while locked, then cached once completed to avoid locking every frame.
    static bool s_versionCompletedCached = false;
    static bool s_cachedUpdateAvailable = false;
    static std::string s_cachedLatestTag;
    static std::string s_cachedLatestUrl;
    static std::string s_cachedVersionError;

    if (!s_versionCompletedCached || _isVisible)
    {
        std::scoped_lock lock(state.versionCheckMutex);
        s_versionCompletedCached = state.versionCheckCompleted;
        s_cachedUpdateAvailable = state.updateAvailable;
        s_cachedLatestTag = state.latestVersionTag;
        s_cachedLatestUrl = state.latestVersionUrl;
        s_cachedVersionError = state.versionCheckError;
    }

    versionStatus.completed = s_versionCompletedCached;
    versionStatus.updateAvailable = s_cachedUpdateAvailable;
    versionStatus.latestTag = s_cachedLatestTag;
    versionStatus.latestUrl = s_cachedLatestUrl;
    versionStatus.error = s_cachedVersionError;

    ctx.currentVersionText = VersionCheck::CurrentVersionString();

    if (versionStatus.completed && versionStatus.updateAvailable && !versionStatus.latestTag.empty())
    {
        if (updateNoticeTag != versionStatus.latestTag)
        {
            updateNoticeTag = versionStatus.latestTag;
            updateNoticeUrl = versionStatus.latestUrl;
            const auto notice = [&]()
            {
                ImGuiToast updateNotification { ImGuiToastType::Error, updateNoticeTime };
                updateNotification.setTitle("OptiScaler Update available");
                updateNotification.setContent(
                    "Press %s for more info",
                    Keybind::KeyNameFromVirtualKeyCode(config->ShortcutKey.value_or_default()).c_str());
                ImGui::InsertNotification(updateNotification);
                return true;
            };
            static auto res = notice();
        }
    }

    // One-shot startup warning notifications.
    if (!state.postDone)
    {
        if (state.postCodes & PostCode::SlPluginsAlreadyInMemory)
        {
            auto filename = Util::DllPath().filename().string();
            to_lower_in_place(filename);

            ImGuiToast notification { ImGuiToastType::Warning, 10000 };
            notification.setTitle("Late Streamline hook detected");
            notification.setContent(
                "Consider renaming OptiScaler from %s to other supported name.\nYou may experience issues otherwise.",
                filename.c_str());
            ImGui::InsertNotification(notification);
        }

        if (state.postCodes & PostCode::TryingFsr4Fp8OnUnsupported)
        {
            ImGuiToast notification { ImGuiToastType::Warning, 10000 };
            notification.setTitle("Silly goose detected");
            notification.setContent("FSR 4 FP8 only works on AMD");
            ImGui::InsertNotification(notification);
        }

        state.postDone = true;
    }

    // Initialize splash timing and select the splash text once per process.
    if (splashLimit < 1.0f)
    {
        splashStart = now + 100.0;
        splashLimit = splashStart + splashTime;

        std::srand(static_cast<unsigned>(std::time(nullptr)));
        splashMessage = splashText[std::rand() % splashText.size()];
    }
}

void MenuCommon::BeginMenuFrameIfNeeded(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& io = ctx.io;
    auto& now = ctx.now;
    auto& newFrame = ctx.newFrame;

    // New frame check
    if (NeedsMenuFrame(ctx))
    {
        if (!_isUWP)
        {
            ImGui_ImplWin32_NewFrame();
        }
        else
        {
            ImVec2 displaySize { state.screenWidth, state.screenHeight };
            ImGui_ImplUwp_NewFrame(displaySize);
        }

        OptiInput::FeedImGui(_isVisible);

        MenuHdrCheck();
        UpdateOverlayFont();
        ImGui::NewFrame();

        newFrame = true;
    }
}

void MenuCommon::RenderSplashWindow(RenderMenuContext& ctx)
{
    auto config = ctx.config;
    auto& io = ctx.io;
    auto& now = ctx.now;

    constexpr double fadeTime = 1000.0;

    // Splash screen
    if (!config->DisableSplash.value_or_default())
    {
        if (now > splashStart && now < splashLimit)
        {

            ImGui::SetNextWindowSize({ 0.0f, 0.0f });
            ImGui::SetNextWindowBgAlpha(config->FpsOverlayAlpha.value_or_default());
            ImGui::SetNextWindowPos(splashPosition, ImGuiCond_Always);

            float windowAlpha = 1.0f;
            if (auto diff = now - splashStart; diff < fadeTime)
                windowAlpha = static_cast<float>(diff / fadeTime);
            else if (auto diff = splashLimit - now; diff < fadeTime)
                windowAlpha = static_cast<float>(diff / fadeTime);

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, windowAlpha);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));

            if (!config->OverlaysUseTheme.value_or_default())
            {
                ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, toneMapColor(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)));
            }

            if (ImGui::Begin("Splash", nullptr,
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDecoration |
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_NoNav))
            {
                float splashScale = 1.0f;
                float baseScaleHeight = 720.0f;

                if (io.DisplaySize.y > baseScaleHeight)
                    splashScale = io.DisplaySize.y / baseScaleHeight;

                if (config->UseHQFont.value_or_default())
                    ImGui::PushFontSize(std::round(splashScale * fontSize));
                else
                    ImGui::SetWindowFontScale(splashScale);

                ImGui::Text("GNU-Upscaler - %s for menu",
                            Keybind::KeyNameFromVirtualKeyCode(config->ShortcutKey.value_or_default()).c_str());
                ImGui::TextColored(toneMapColor(ImVec4(1.0f, 1.0f, 1.0f, 0.7f)), splashMessage.c_str());

                splashSize = ImGui::GetWindowSize();

                if (config->UseHQFont.value_or_default())
                    ImGui::PopFontSize();

                ImGui::End();

                splashPosition.x = 0.0f; // io.DisplaySize.x - splashWinSize.x;
                splashPosition.y = io.DisplaySize.y - splashSize.y;
            }

            if (!config->OverlaysUseTheme.value_or_default())
                ImGui::PopStyleColor(4);
            else
                ImGui::PopStyleColor(2);

            ImGui::PopStyleVar(2);
        }
    }
}

void MenuCommon::RenderNotifications(RenderMenuContext& ctx)
{
    if (ImGui::notifications.empty())
        return;

    auto config = ctx.config;
    auto& io = ctx.io;

    // Notifications
    const UiTargetMode uiTargetMode = getUiTargetMode();
    const bool tonemapRequired = uiTargetMode != UiTargetMode::SDR;

    float screenHeight = State::Instance().screenHeight;
    if (io.DisplaySize.y != 0)
        screenHeight = io.DisplaySize.y;

    // Map resolution height to scale, 0.5 for 480p, 2.0 for 1440p
    constexpr float slope = (2.0f - 0.5f) / (1440.f - 480.f);
    float notificationScale = 0.5f + slope * (screenHeight - 480.f);
    notificationScale = std::clamp(notificationScale, 0.5f, 2.0f);

    if (config->UseHQFont.value_or_default())
        ImGui::PushFontSize(std::round(notificationScale * fontSize));

    // No fallback font, SetWindowFontScale needs to be called after Begin()

    ImGui::RenderNotifications(ImGuiToastPos::TopCenter, notificationScale, tonemapRequired);

    if (config->UseHQFont.value_or_default())
        ImGui::PopFontSize();
}

void MenuCommon::UpdateFrameTimeAverages(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& frameTime = ctx.frameTime;
    auto& frameRate = ctx.frameRate;
    auto& frameTimesCalculated = ctx.frameTimesCalculated;
    auto& menuResScale = ctx.menuResScale;
    auto& fpsScale = ctx.fpsScale;
    auto& averageFrameTime = ctx.averageFrameTime;
    auto& averageUpscalerFT = ctx.averageUpscalerFT;

    // FPS Overlay font
    fpsScale = config->FpsScale.value_or(menuResScale);

    // Update frame time & upscaler time averages
    averageFrameTime = 0.0f;
    averageUpscalerFT = 0.0f;

    if (config->ShowFps.value_or_default() || _isVisible)
    {
        float frameCnt = 0;
        frameTime = 0;
        for (size_t i = 299; i > 199; i--)
        {
            if (state.frameTimes[i] > 0.0)
            {
                frameTime += state.frameTimes[i];
                frameCnt++;
            }
        }

        frameTime /= frameCnt;
        frameRate = 1000.0 / frameTime;
        frameTimesCalculated = true;

        // Vulkan FG output timing is already averaged across the last 125 ms.
        // Use it directly for the current FPS readout; preserve the shared
        // history for the separately labelled average and frame-time graph.
        if (ctx.fgOutputFrameTimeMs > 0.0)
        {
            frameTime = ctx.fgOutputFrameTimeMs;
            frameRate = 1000.0 / frameTime;
        }

        float lastFT = static_cast<float>(state.frameTimes.empty() ? 0.0f : state.frameTimes.back());
        float lastUT = static_cast<float>(state.upscaleTimes.empty() ? 0.0f : state.upscaleTimes.back());

        if (!fgOutputPresentRate.TakeIntervals([](double ms) { gFrameTimes.Push(static_cast<float>(ms)); }))
            gFrameTimes.Push(lastFT);

        gUpscalerTimes.Push(lastUT);

        averageFrameTime = gFrameTimes.Average();
        averageUpscalerFT = gUpscalerTimes.Average();

        // Only poll latency snapshots when latency rows/graph or the menu are actually visible
        bool needLatencyStats = _isVisible;
        if (!needLatencyStats && config->ShowFps.value_or_default())
        {
            const auto overlayType = config->FpsOverlayType.value_or_default();
            if (overlayType >= FpsOverlay_LowLatencyTimings)
            {
                needLatencyStats = true;
            }
            else if (overlayType == FpsOverlay_Custom)
            {
                for (const auto& entry : OverlayRows(overlayType))
                {
                    if (entry.shown &&
                        (entry.row == OverlayRow_SystemLatency || entry.row == OverlayRow_SystemLatencyGraph ||
                         entry.row == OverlayRow_FrameLatency || entry.row == OverlayRow_FrameLatencyGraph ||
                         entry.row == OverlayRow_InputLatency || entry.row == OverlayRow_InputLatencyGraph))
                    {
                        needLatencyStats = true;
                        break;
                    }
                }
            }
        }

        if (!needLatencyStats)
            return;

        // Compute system, frame, and input latency metrics for before/after reprojection comparison
        LatencySnapshot latSnap {};
        InputCommon::get_latency_snapshot(latSnap);

        auto fg = state.CurrentFG();
        const auto* rp = fg ? fg->GetReproject() : nullptr;
        const auto fgMeter = FGMeter::Get();
        const uint32_t interpolatedFrameCount =
            (fg != nullptr && fg->IsActive() && !fg->IsPaused()) ? fg->GetInterpolatedFrameCount() : 0u;

        const double safeFrameMs = (std::isfinite(frameTime) && frameTime > 0.0) ? frameTime : lastFT;
        const double baseFrameMs =
            std::clamp(interpolatedFrameCount > 0 ? safeFrameMs * (interpolatedFrameCount + 1) : safeFrameMs, 0.5,
                       500.0);
        const double lastSleepMs = std::clamp(InputCommon::peek_sleep_ms(), 0.0, baseFrameMs);
        const double activeGpuTailMs = std::max(0.0, baseFrameMs - lastSleepMs);
        const double reprojGpuMs = std::max(0.0, state.lastReprojectGpuMs.load(std::memory_order_relaxed));

        const bool reprojActive = (fg != nullptr && fg->IsActive() && !fg->IsPaused() && fg->IsReprojectionActive() &&
                                   rp != nullptr && !rp->IsBypassed());
        const bool reprojLateLatch = reprojActive && rp->IsLateLatchActive();
        const uint32_t inputLagFrames = rp ? rp->InputLagFrames() : 0u;

        const uint64_t simSinceNs = fg ? fg->GetLastTimeSinceSimStartNs() : 0ULL;
        const double simSinceMs =
            (simSinceNs > 200'000ULL && simSinceNs < 250'000'000ULL) ? (static_cast<double>(simSinceNs) / 1'000'000.0)
                                                                      : 0.0;

        // Frame Latency: sim start to GPU completion / present
        double frameLatMs = 0.0;
        if (latSnap.valid && latSnap.hasRealGpuTiming && latSnap.totalPcLatencyMs > 0.0)
            frameLatMs = latSnap.totalPcLatencyMs;
        else if (latSnap.valid && latSnap.simToPresentMs > 0.0)
            frameLatMs = latSnap.simToPresentMs + activeGpuTailMs;
        else if (simSinceMs > 0.0)
            frameLatMs = simSinceMs + activeGpuTailMs;
        else
            frameLatMs = baseFrameMs + std::clamp(state.lastFGPresentMs, 0.0, baseFrameMs);

        if (interpolatedFrameCount > 0)
            frameLatMs += baseFrameMs * 0.5;

        // Input Latency: mouse poll -> camera reaction on screen
        const double pollHalfMs =
            std::clamp(InputCollection::getInstance().readAvgMousePollMs() * 0.5, 0.06, 8.0);
        const double simAgeMs =
            (simSinceMs > 0.0) ? simSinceMs
                               : ((latSnap.valid && latSnap.simToPresentMs > 0.0) ? latSnap.simToPresentMs : baseFrameMs);
        const double baseInputLatMs = pollHalfMs + simAgeMs + inputLagFrames * baseFrameMs;

        double inputLatMs = baseInputLatMs;
        if (reprojActive)
        {
            if (reprojLateLatch)
                inputLatMs = pollHalfMs + reprojGpuMs;
            else
                inputLatMs = pollHalfMs + reprojGpuMs + std::clamp(state.lastFGPresentMs, 0.0, baseFrameMs) * 0.5;
        }

        // System Latency: full end-to-end input-to-photon latency
        const double baseSystemLatMs = frameLatMs + pollHalfMs + inputLagFrames * baseFrameMs;
        const double queueScanoutMs =
            (fgMeter.valid && fgMeter.queued > 0) ? (fgMeter.queued * safeFrameMs)
                                                  : (interpolatedFrameCount > 0 ? safeFrameMs * 0.5 : 0.0);

        double systemLatMs = baseSystemLatMs;
        double savedMs = 0.0;
        if (reprojActive)
        {
            if (reprojLateLatch)
                systemLatMs = std::min(baseSystemLatMs, pollHalfMs + reprojGpuMs + queueScanoutMs);
            else
                systemLatMs = std::max(
                    inputLatMs, baseSystemLatMs - std::max(0.0, simAgeMs + inputLagFrames * baseFrameMs - reprojGpuMs));
            savedMs = std::max(0.0, baseSystemLatMs - systemLatMs);
        }

        auto sanitize = [](double v) -> float
        { return std::isfinite(v) ? static_cast<float>(std::clamp(v, 0.0, 500.0)) : 0.0f; };

        const float sLat = sanitize(systemLatMs);
        const float fLat = sanitize(frameLatMs);
        const float iLat = sanitize(inputLatMs);

        gSystemLatencies.Push(sLat);
        gFrameLatencies.Push(fLat);
        gInputLatencies.Push(iLat);

        gLatencyOverlay.systemLatencyMs = sLat;
        gLatencyOverlay.avgSystemLatencyMs = gSystemLatencies.Average();
        gLatencyOverlay.frameLatencyMs = fLat;
        gLatencyOverlay.avgFrameLatencyMs = gFrameLatencies.Average();
        gLatencyOverlay.inputLatencyMs = iLat;
        gLatencyOverlay.avgInputLatencyMs = gInputLatencies.Average();
        gLatencyOverlay.reprojSavedMs = std::isfinite(savedMs) ? savedMs : 0.0;
        gLatencyOverlay.reprojGpuMs = reprojGpuMs;
        gLatencyOverlay.reprojWarpDeg = rp ? rp->LastWarpDeg() : 0.0f;
        gLatencyOverlay.reprojActive = reprojActive;
        gLatencyOverlay.reprojLateLatch = reprojLateLatch;
    }
}

void MenuCommon::RenderPerformanceOverlay(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& io = ctx.io;
    auto& currentFeature = ctx.currentFeature;
    auto& now = ctx.now;
    auto& frameTime = ctx.frameTime;
    auto& frameRate = ctx.frameRate;
    auto& menuResScale = ctx.menuResScale;
    auto& fpsScale = ctx.fpsScale;
    auto& averageFrameTime = ctx.averageFrameTime;
    auto& averageUpscalerFT = ctx.averageUpscalerFT;

    // If Fps overlay is visible
    if (config->ShowFps.value_or_default())
    {
        bool stylePushed = false;

        const static auto defaultStyle = ImGuiStyle();

        // Rescale the fps overlay every frame because it shares style with the main menu
        if (config->FpsScale.has_value() && config->FpsScale.value() != menuResScale)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, defaultStyle.WindowPadding * fpsScale);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, defaultStyle.FramePadding * fpsScale);
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, defaultStyle.CellPadding * fpsScale);
            ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextPadding, defaultStyle.SeparatorTextPadding * fpsScale);

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, defaultStyle.ItemSpacing * fpsScale);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, defaultStyle.ItemInnerSpacing * fpsScale);
            ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, defaultStyle.IndentSpacing * fpsScale);

            stylePushed = true;
        }

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, config->FpsOverlayRounding.value_or_default() * fpsScale);

        // Set overlay position
        ImGui::SetNextWindowPos(overlayPosition, ImGuiCond_Always);

        // Set overlay window properties
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));  // Transparent border
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0)); // Transparent frame background

        if (!config->OverlaysUseTheme.value_or_default())
        {
            ImGui::PushStyleColor(ImGuiCol_Text,
                                  toneMapColor(RgbToColor(config->FpsOverlayLabelColor.value_or_default())));
            ImGui::PushStyleColor(ImGuiCol_WindowBg,
                                  toneMapColor(RgbToColor(config->FpsOverlayBGColor.value_or_default())));
        }

        // The background is drawn below, so a corner can stay square
        ImGui::SetNextWindowBgAlpha(0.0f);

        if (!config->OverlaysUseTheme.value_or_default())
        {
            ImGui::PushStyleColor(ImGuiCol_PlotLines,
                                  toneMapColor(RgbToColor(config->FpsOverlayGraphColor.value_or_default())));
        }

        if (ImGui::Begin("Performance Overlay", nullptr,
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav))
        {
            // Rounded corners, except one that touches two edges of the screen
            {
                const ImVec2 min = ImGui::GetWindowPos();
                const ImVec2 max = min + ImGui::GetWindowSize();
                const bool left = min.x <= 0.5f;
                const bool right = max.x >= io.DisplaySize.x - 0.5f;
                const bool top = min.y <= 0.5f;
                const bool bottom = max.y >= io.DisplaySize.y - 0.5f;

                ImDrawFlags corners = 0;
                if (!(top && left))
                    corners |= ImDrawFlags_RoundCornersTopLeft;
                if (!(top && right))
                    corners |= ImDrawFlags_RoundCornersTopRight;
                if (!(bottom && left))
                    corners |= ImDrawFlags_RoundCornersBottomLeft;
                if (!(bottom && right))
                    corners |= ImDrawFlags_RoundCornersBottomRight;

                auto background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
                background.w = config->FpsOverlayAlpha.value_or_default() * ImGui::GetStyle().Alpha;

                // The whole window, its content is clipped inside the padding
                auto drawList = ImGui::GetWindowDrawList();
                drawList->PushClipRect(min, max, false);
                drawList->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(background),
                                        ImGui::GetStyle().WindowRounding,
                                        corners != 0 ? corners : ImDrawFlags_RoundCornersNone);
                drawList->PopClipRect();
            }

            std::string api;
            if (IdentifyGpu::gameUsesDxvk())
            {
                if (state.swapchainInteropApi == SwapchainInteropApi::None)
                    api = "DXVK";
                else
                    api = "DXVK w/Dx12";
            }
            else if (IdentifyGpu::gameUsesVkd3dProton())
            {
                api = "VKD3D";
            }
            else
            {
                switch (state.swapchainApi)
                {
                case Vulkan:
                    api = "VLK";
                    break;

                case DX11:
                    api = "D3D11";
                    break;

                case DX12:
                    if (state.swapchainInteropApi == SwapchainInteropApi::Dx11wDx12)
                        api = "D3D11 w/DX12";
                    else
                        api = "D3D12";

                    break;

                default:
                    switch (state.api)
                    {
                    case Vulkan:
                        api = "VLK";
                        break;

                    case DX11:
                        api = "D3D11";
                        break;

                    case DX12:
                        api = "D3D12";
                        break;

                    default:
                        api = "???";
                        break;
                    }

                    break;
                }
            }

            // Overlay font and size, the menu's unless set
            const float overlayFontPx = std::round(fpsScale * config->FpsOverlayFontSize.value_or(fontSize));

            if (gOverlayFont != nullptr)
                ImGui::PushFont(gOverlayFont, overlayFontPx);
            else
                ImGui::PushFontSize(overlayFontPx);

            auto fg = state.CurrentFG();
            auto fgText =
                (fg != nullptr && fg->IsActive() && !fg->IsPaused()) ? std::string(fg->Name()) : std::string();

            const int fakeFramesCount = state.dlssgDetectedInterpolationCount;
            auto formatFg = [&](std::string_view name, int maxFakeFrames)
            {
                if (fakeFramesCount > maxFakeFrames)
                    return std::format("{} Doesn't support more than {}x", name, maxFakeFrames);

                else if (fakeFramesCount == 0)
                    return std::format("{} off", name);

                return std::format("{} x{}", name, fakeFramesCount + 1);
            };

            const FGNvngxReplacement activeNvngxFg = state.activeFgNvngx;
            if (activeNvngxFg == FGNvngxReplacement::Arturs)
            {
                fgText = formatFg("Enabler", Nvngx_FG::getMaxFakeFramesCount());
            }
            else if (activeNvngxFg == FGNvngxReplacement::Nukems)
            {
                fgText = formatFg("Nukems", Nvngx_FG::getMaxFakeFramesCount());
            }
            else if (activeNvngxFg == FGNvngxReplacement::FFX)
            {
                fgText = formatFg("FFX", Nvngx_FG::getMaxFakeFramesCount());
            }
            else if (activeNvngxFg == FGNvngxReplacement::Combo)
            {
                fgText = formatFg("Combo", Nvngx_FG::getMaxFakeFramesCount());
            }
            else if (activeNvngxFg == FGNvngxReplacement::Custom)
            {
                fgText = formatFg(state.activeFgNvngxCustom, Nvngx_FG::getMaxFakeFramesCount());
            }
            else if (state.activeFgOutput == FGOutput::DLSSG && fg)
            {
                fgText = formatFg("DLSSG", fg->GetMaxInterpolationCount());
            }

            const auto overlayType = config->FpsOverlayType.value_or_default();
            const bool hasFeature = currentFeature && !currentFeature->IsFrozen();

            // Lines are made of labels (names, separators, info) and values, each with its own color and size
            struct OverlayPart
            {
                std::string text;
                bool value = false;
                float width = 0.0f;
                std::vector<int> padding; // Digits in front of each number of a value
            };

            struct OverlayLine
            {
                std::vector<OverlayPart> parts;
                ImVec2 size { 0.0f, 0.0f };
                int row = OverlayRow_Fps;
                // A graph row has no parts, nor the low latency row
                const char* graphId = nullptr;
                RingBuffer<float, plotWidth>* graphData = nullptr;
                float graphMax = 0.0f;
                bool lowLatency = false;

                OverlayLine& Label(std::string text)
                {
                    if (!text.empty())
                        parts.push_back({ std::move(text), false });

                    return *this;
                }

                // The id keeps the value's widest width across frames
                OverlayLine& Value(const char* id, std::string text)
                {
                    auto padding = OverlayValuePadding(id, text);
                    parts.push_back({ std::move(text), true, 0.0f, std::move(padding) });
                    return *this;
                }
            };

            const bool compact = config->FpsOverlayCompactLabels.value_or_default();
            auto L = [compact](const char* full, const char* shorter) { return std::string(compact ? shorter : full); };
            const bool averages = !config->FpsOverlayHideAverages.value_or_default();

            std::string featureText;

            if (hasFeature)
            {
                const bool usesDx12CompatLayer = currentFeature->IsWithDx12();

                featureText = StrFmt("%s -> %s%s", ApiUpscalerInputName(state.currentInputApiName).c_str(),
                                     NameWithVersion(currentFeature).c_str(), usesDx12CompatLayer ? " w/Dx12" : "");
            }

            uint32_t interpolatedFrameCount = 0;
            if (fg != nullptr && fg->IsActive() && !fg->IsPaused())
                interpolatedFrameCount = fg->GetInterpolatedFrameCount();

            // The values that change every frame, as their average over the update interval so they can be read
            struct ShownTimes
            {
                double frameRate = 0.0;
                double frameTime = 0.0;
                double averageFrameTime = 0.0;
                double lastFrameTime = 0.0;
                double lastUpscalerTime = 0.0;
                double averageUpscalerTime = 0.0;
                double systemLatency = 0.0;
                double avgSystemLatency = 0.0;
                double frameLatency = 0.0;
                double avgFrameLatency = 0.0;
                double inputLatency = 0.0;
                double avgInputLatency = 0.0;
                double reprojSavedMs = 0.0;
                double reprojGpuMs = 0.0;
            };

            static ShownTimes shown;
            static ShownTimes summed;
            static uint32_t summedFrames = 0;
            static double shownAt = 0.0;

            summed.frameRate += frameRate;
            summed.frameTime += frameTime;
            summed.averageFrameTime += averageFrameTime;
            summed.lastFrameTime += state.frameTimes.empty() ? 0.0 : state.frameTimes.back();
            summed.lastUpscalerTime += state.upscaleTimes.empty() ? 0.0 : state.upscaleTimes.back();
            summed.averageUpscalerTime += averageUpscalerFT;
            summed.systemLatency += gLatencyOverlay.systemLatencyMs;
            summed.avgSystemLatency += gLatencyOverlay.avgSystemLatencyMs;
            summed.frameLatency += gLatencyOverlay.frameLatencyMs;
            summed.avgFrameLatency += gLatencyOverlay.avgFrameLatencyMs;
            summed.inputLatency += gLatencyOverlay.inputLatencyMs;
            summed.avgInputLatency += gLatencyOverlay.avgInputLatencyMs;
            summed.reprojSavedMs += gLatencyOverlay.reprojSavedMs;
            summed.reprojGpuMs += gLatencyOverlay.reprojGpuMs;
            summedFrames++;

            const float updateIntervalMs = config->FpsOverlayUpdateInterval.value_or_default();

            if (updateIntervalMs < 1.0f || shownAt <= 0.001 || now < shownAt || now - shownAt >= updateIntervalMs)
            {
                const double frames = static_cast<double>(summedFrames);
                shown = { summed.frameRate / frames,          summed.frameTime / frames,
                          summed.averageFrameTime / frames,   summed.lastFrameTime / frames,
                          summed.lastUpscalerTime / frames,   summed.averageUpscalerTime / frames,
                          summed.systemLatency / frames,      summed.avgSystemLatency / frames,
                          summed.frameLatency / frames,       summed.avgFrameLatency / frames,
                          summed.inputLatency / frames,       summed.avgInputLatency / frames,
                          summed.reprojSavedMs / frames,      summed.reprojGpuMs / frames };

                summed = {};
                summedFrames = 0;
                shownAt = now;
            }

            // With frame generation also the base frame rate
            const std::string fpsValue =
                interpolatedFrameCount
                    ? StrFmt("%.1f/%.1f", shown.frameRate, shown.frameRate / (double) (interpolatedFrameCount + 1))
                    : StrFmt("%.1f", shown.frameRate);

            const auto overlayRows = OverlayRows(overlayType);
            std::array<bool, OverlayRow_COUNT> rowShown {};

            for (const auto& entry : overlayRows)
                rowShown[entry.row] = entry.shown;

            // Low latency timings, polled while their row is shown
            constexpr auto delayBetweenPollsMs = 500;
            static auto previousPoll = 0.0;
            static bool gotData = false;
            static TimingData timingData {};

            if (rowShown[OverlayRow_LowLatency] && (previousPoll <= 0.001 || previousPoll + delayBetweenPollsMs < now))
            {
                gotData = InputCommon::get_timing_data(timingData);
                previousPoll = now;
            }

            std::array<std::optional<OverlayLine>, OverlayRow_COUNT> rows;

            const auto fpsRow = OverlayFpsRow(overlayType);

            if (fpsRow == FpsOverlayFpsRow_JustFps)
            {
                rows[OverlayRow_Fps] = OverlayLine().Value("fps", fpsValue).Label(" ");
            }
            else
            {
                OverlayLine line;
                line.Label(api + L(" | FPS: ", " | FPS ")).Value("fps", fpsValue);

                if (fpsRow == FpsOverlayFpsRow_FrameTime)
                    line.Label(", ").Value("fpsFrameTime", StrFmt("%.2f ms", shown.frameTime));
                else if (averages)
                    line.Label(L(", Avg: ", " Avg "))
                        .Value("fpsAverage", StrFmt("%.1f", 1000.0 / shown.averageFrameTime));

                if (!fgText.empty())
                    line.Label(" (" + fgText + ")");

                if (!featureText.empty())
                    line.Label(" | " + featureText);

                rows[OverlayRow_Fps] = std::move(line);
            }

            if (hasFeature && currentFeature->RenderWidth() > 0)
            {
                const float ratio = (float) currentFeature->TargetWidth() / (float) currentFeature->RenderWidth();

                OverlayLine line;
                line.Label(L("Upscale: ", "UPS "))
                    .Value("upscale", StrFmt("%ux%u -> %ux%u (%.2fx)", currentFeature->RenderWidth(),
                                             currentFeature->RenderHeight(), currentFeature->TargetWidth(),
                                             currentFeature->TargetHeight(), ratio));

                rows[OverlayRow_Upscale] = std::move(line);
            }

            auto graphRow = [](const char* id, RingBuffer<float, plotWidth>* data, float max)
            {
                OverlayLine line;
                line.graphId = id;
                line.graphData = data;
                line.graphMax = max;

                return line;
            };

            rows[OverlayRow_FrameTime] = OverlayLine()
                                             .Label(L("Frame Time: ", "FT "))
                                             .Value("frameTime", StrFmt("%.2f ms", shown.lastFrameTime));

            if (averages)
                rows[OverlayRow_FrameTime]
                    ->Label(L(", Avg: ", " Avg "))
                    .Value("frameTimeAverage", StrFmt("%.2f ms", shown.averageFrameTime));

            rows[OverlayRow_FrameTimeGraph] = graphRow("##FrameTimeGraph", &gFrameTimes, 66.6f);

            rows[OverlayRow_UpscalerTime] = OverlayLine()
                                                .Label(L("Upscaler Time: ", "UT "))
                                                .Value("upscalerTime", StrFmt("%.2f ms", shown.lastUpscalerTime));

            if (averages)
                rows[OverlayRow_UpscalerTime]
                    ->Label(L(", Avg: ", " Avg "))
                    .Value("upscalerTimeAverage", StrFmt("%.2f ms", shown.averageUpscalerTime));

            rows[OverlayRow_UpscalerTimeGraph] = graphRow("##UpscalerFrameTimeGraph", &gUpscalerTimes, 20.0f);

            if (gotData && timingData.timeRange.has_value())
            {
                rows[OverlayRow_LowLatency] = OverlayLine();
                rows[OverlayRow_LowLatency]->lowLatency = true;
            }

            rows[OverlayRow_SystemLatency] = OverlayLine()
                                                 .Label(L("System Latency: ", "SYS "))
                                                 .Value("sysLatency", StrFmt("%.1f ms", shown.systemLatency));
            if (averages)
                rows[OverlayRow_SystemLatency]
                    ->Label(L(", Avg: ", " Avg "))
                    .Value("sysLatencyAvg", StrFmt("%.1f ms", shown.avgSystemLatency));
            if (shown.reprojSavedMs >= 0.5)
                rows[OverlayRow_SystemLatency]->Label(StrFmt(" (-%.1f ms)", shown.reprojSavedMs));

            rows[OverlayRow_SystemLatencyGraph] = graphRow("##SystemLatencyGraph", &gSystemLatencies, 100.0f);

            rows[OverlayRow_FrameLatency] = OverlayLine()
                                                .Label(L("Frame Latency: ", "FRM "))
                                                .Value("frmLatency", StrFmt("%.1f ms", shown.frameLatency));
            if (averages)
                rows[OverlayRow_FrameLatency]
                    ->Label(L(", Avg: ", " Avg "))
                    .Value("frmLatencyAvg", StrFmt("%.1f ms", shown.avgFrameLatency));
            if (shown.reprojGpuMs > 0.01)
                rows[OverlayRow_FrameLatency]->Label(StrFmt(" (Reproj %.2f ms)", shown.reprojGpuMs));

            rows[OverlayRow_FrameLatencyGraph] = graphRow("##FrameLatencyGraph", &gFrameLatencies, 100.0f);

            rows[OverlayRow_InputLatency] = OverlayLine()
                                                .Label(L("Input Latency: ", "INP "))
                                                .Value("inpLatency", StrFmt("%.1f ms", shown.inputLatency));
            if (averages)
                rows[OverlayRow_InputLatency]
                    ->Label(L(", Avg: ", " Avg "))
                    .Value("inpLatencyAvg", StrFmt("%.1f ms", shown.avgInputLatency));
            if (gLatencyOverlay.reprojActive)
                rows[OverlayRow_InputLatency]->Label(gLatencyOverlay.reprojLateLatch ? " [LL]" : " [CPU]");

            rows[OverlayRow_InputLatencyGraph] = graphRow("##InputLatencyGraph", &gInputLatencies, 50.0f);

            std::vector<OverlayLine> lines;
            for (const auto& entry : overlayRows)
            {
                if (entry.shown && rows[entry.row].has_value())
                {
                    lines.push_back(std::move(rows[entry.row].value()));
                    lines.back().row = entry.row;
                }
            }

            ImFont* font = ImGui::GetFont();
            const float basePx = ImGui::GetFontSize();
            const float labelPx = std::round(basePx * config->FpsOverlayLabelScale.value_or_default());
            const float valuePx = std::round(basePx * config->FpsOverlayValueScale.value_or_default());

            const ImU32 labelColor = ImGui::GetColorU32(ImGuiCol_Text);
            const ImU32 valueColor = config->OverlaysUseTheme.value_or_default()
                                         ? labelColor
                                         : ImGui::ColorConvertFloat4ToU32(toneMapColor(
                                               RgbToColor(config->FpsOverlayValueColor.value_or_default())));

            // A stronger shadow is thicker and darker
            const auto shadowType = config->FpsOverlayShadowType.value_or_default();
            const float shadowStrength = config->FpsOverlayShadowStrength.value_or_default();
            const float shadowSize = std::max(1.0f, std::round(basePx / 14.0f * (0.5f + shadowStrength * 1.5f)));
            auto shadowVec = toneMapColor(RgbToColor(config->FpsOverlayShadowColor.value_or_default()));
            shadowVec.w = 0.35f + 0.65f * shadowStrength;
            const ImU32 shadowColor = ImGui::ColorConvertFloat4ToU32(shadowVec);

            // The outline is a filled circle of opaque copies around the text, translucent ones would add up unevenly
            std::vector<ImVec2> outlineOffsets;

            if (shadowType == FpsOverlayShadow_Outline)
            {
                const int radius = static_cast<int>(shadowSize);
                const int limit = radius * radius + radius;

                for (int dy = -radius; dy <= radius; dy++)
                {
                    for (int dx = -radius; dx <= radius; dx++)
                    {
                        if ((dx != 0 || dy != 0) && dx * dx + dy * dy <= limit)
                            outlineOffsets.emplace_back(static_cast<float>(dx), static_cast<float>(dy));
                    }
                }

                shadowVec.w = 1.0f;
            }

            const ImU32 outlineColor = ImGui::ColorConvertFloat4ToU32(shadowVec);

            auto partPx = [&](const OverlayPart& part) { return part.value ? valuePx : labelPx; };

            // Digits of the values take the widest digit's width, so changing numbers don't shift with fonts whose
            // digits differ in width
            float digitWidth = 0.0f;
            for (char digit = '0'; digit <= '9'; digit++)
                digitWidth = std::max(digitWidth, font->CalcTextSizeA(valuePx, FLT_MAX, 0.0f, &digit, &digit + 1).x);

            // Calls place(begin, end, x) for the part's text, the value's digits one at a time centered in their
            // width and each number after its padding. The part's width.
            auto layoutPart = [&](const OverlayPart& part, auto&& place)
            {
                const float px = partPx(part);
                const char* begin = part.text.c_str();
                const char* text = begin;
                const char* end = text + part.text.size();
                float x = 0.0f;
                size_t number = 0;

                auto isDigit = [&](const char* c) { return part.value && *c >= '0' && *c <= '9'; };

                while (text < end)
                {
                    if (isDigit(text))
                    {
                        if ((text == begin || !isDigit(text - 1)) && number < part.padding.size())
                            x += part.padding[number++] * digitWidth;

                        const float width = font->CalcTextSizeA(px, FLT_MAX, 0.0f, text, text + 1).x;
                        place(text, text + 1, x + std::round((digitWidth - width) * 0.5f));
                        x += digitWidth;
                        text++;
                        continue;
                    }

                    const char* runEnd = text;
                    while (runEnd < end && !isDigit(runEnd))
                        runEnd++;

                    place(text, runEnd, x);
                    x += font->CalcTextSizeA(px, FLT_MAX, 0.0f, text, runEnd).x;
                    text = runEnd;
                }

                return x;
            };

            auto measureLine = [&](OverlayLine& line)
            {
                ImVec2 size { 0.0f, 0.0f };

                for (auto& part : line.parts)
                {
                    const float px = partPx(part);
                    part.width = layoutPart(part, [](const char*, const char*, float) {});
                    size.x += part.width;
                    size.y = std::max(size.y, px);
                }

                line.size = size;
            };

            for (auto& line : lines)
                measureLine(line);

            // On whole pixels, the shadows of a line under all its text so they don't cover the next part
            auto drawText = [&](ImDrawList* drawList, float px, ImVec2 pos, ImU32 color, const char* text,
                                const char* end, bool shadowPass)
            {
                pos = ImVec2(std::round(pos.x), std::round(pos.y));

                if (!shadowPass)
                {
                    drawList->AddText(font, px, pos, color, text, end);
                }
                else if (shadowType == FpsOverlayShadow_Shadow)
                {
                    for (float d = 1.0f; d <= shadowSize; d++)
                        drawList->AddText(font, px, ImVec2(pos.x + d, pos.y + d), shadowColor, text, end);
                }
                else if (shadowType == FpsOverlayShadow_Outline)
                {
                    for (const auto& offset : outlineOffsets)
                        drawList->AddText(font, px, pos + offset, outlineColor, text, end);
                }
            };

            auto lineAscent = [&](const OverlayLine& line)
            {
                float ascent = 0.0f;
                for (const auto& part : line.parts)
                    ascent = std::max(ascent, font->GetFontBaked(partPx(part))->Ascent);

                return ascent;
            };

            // For a horizontal overlay, where the lines side by side share one baseline
            float sharedAscent = 0.0f;

            // Parts of different sizes share the baseline
            auto drawLine = [&](OverlayLine& line)
            {
                if (line.size.y == 0.0f && !line.parts.empty())
                    measureLine(line);

                const float maxAscent = std::max(lineAscent(line), sharedAscent);

                auto drawList = ImGui::GetWindowDrawList();
                const auto start = ImGui::GetCursorScreenPos();

                for (const bool shadowPass : { true, false })
                {
                    if (shadowPass && shadowType == FpsOverlayShadow_Off)
                        continue;

                    auto pos = start;

                    for (const auto& part : line.parts)
                    {
                        const float px = partPx(part);
                        const float y = pos.y + maxAscent - font->GetFontBaked(px)->Ascent;
                        const ImU32 color = part.value ? valueColor : labelColor;

                        layoutPart(part, [&](const char* text, const char* end, float x)
                                   { drawText(drawList, px, ImVec2(pos.x + x, y), color, text, end, shadowPass); });

                        pos.x += part.width;
                    }
                }

                ImGui::Dummy(ImVec2(line.size.x, line.size.y + maxAscent - lineAscent(line)));
            };

            const bool horizontal = config->FpsOverlayHorizontal.value_or_default();
            const float graphHeight = config->FpsOverlayGraphHeight.value_or_default();

            ImVec2 plotSize;
            if (horizontal)
            {
                plotSize = { fpsScale * 150, fpsScale * 16 * graphHeight };
            }
            else
            {
                // Graphs match the widest text line
                auto textWidth = 0.0f;
                for (const auto& line : lines)
                    textWidth = std::max(textWidth, line.size.x);

                plotSize = { std::max(textWidth, fpsScale * 300.0f), fpsScale * 30 * graphHeight };
            }

            // Rows are apart by the row spacing, by default as ImGui::Spacing() puts them
            const float itemSpacingY = ImGui::GetStyle().ItemSpacing.y;
            const float rowSpacing = config->FpsOverlayRowSpacing.has_value()
                                         ? config->FpsOverlayRowSpacing.value() * fpsScale
                                         : itemSpacingY * 2.0f;

            // The timings as lines of text, as wide as the graphs so their bars fit
            const ImVec2 itemSpacing = ImGui::GetStyle().ItemSpacing;

            auto drawLowLatency = [&]()
            {
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, itemSpacing);
                ImGui::BeginGroup();

                ImDrawList* drawList = ImGui::GetWindowDrawList();
                constexpr float offsetForText = 155;

                const auto& rangeInNs = timingData.timeRange.value().length;

                UINT64 localFrameCount = 0;

                if (fg != nullptr)
                    localFrameCount = fg->FrameCount();

                // Text lines with the overlay's shadow or outline under them
                auto shadowedText = [&](ImU32 color, const std::string& text)
                {
                    const char* begin = text.c_str();
                    const char* end = begin + text.size();
                    drawText(drawList, ImGui::GetFontSize(), ImGui::GetCursorScreenPos(), color, begin, end, true);

                    ImGui::PushStyleColor(ImGuiCol_Text, color);
                    ImGui::TextUnformatted(begin, end);
                    ImGui::PopStyleColor();
                };

                // OverlayLine frameIds;
                // frameIds.Label("FGId: ")
                //     .Value("lowLatencyFgId", StrFmt("%llu", localFrameCount))
                //     .Label(", RfxId: ")
                //     .Value("lowLatencyRfxId", StrFmt("%llu", state.reflexFrameId));
                // drawLine(frameIds);
                OverlayLine wholeFrame;
                wholeFrame.Label("Low latency timings, whole frame: ")
                    .Value("lowLatencyFrame", StrFmt("%.1fms", rangeInNs / 1000.0));
                drawLine(wholeFrame);

                const auto maxWidth = horizontal ? fpsScale * 300.0f : plotSize.x;

                const auto drawTiming = [&](const auto& timingOpt, const char* desc, ImVec4 color)
                {
                    if (!timingOpt.has_value())
                        return;

                    auto toneMappedColor = toneMapColor(color);

                    const auto& timing = timingOpt.value();
                    float duration = static_cast<float>(timing.length * rangeInNs / 1000.0);

                    shadowedText(ImGui::ColorConvertFloat4ToU32(toneMappedColor),
                                 StrFmt("%-12s %4.1fms", desc, duration));

                    auto leftLimit = ImGui::GetItemRectMin().x + offsetForText * fpsScale;

                    auto start = static_cast<float>(leftLimit + (ImGui::GetItemRectMin().x + maxWidth - leftLimit) *
                                                                    timing.position);

                    auto end =
                        static_cast<float>(start + (ImGui::GetItemRectMin().x + maxWidth - leftLimit) * timing.length);

                    auto pos = ImVec2(start, ImGui::GetItemRectMin().y);
                    auto size = ImVec2(end, ImGui::GetItemRectMax().y);

                    drawList->AddRectFilled(pos, size, ImGui::ColorConvertFloat4ToU32(toneMappedColor));
                };

                drawTiming(timingData.simulation, "Simulation", ImVec4(0.768f, 0.169f, 0.169f, 1.0f));
                drawTiming(timingData.renderSubmit, "RenderSubmit", ImVec4(0.235f, 0.705f, 0.294f, 1.0f));
                drawTiming(timingData.present, "Present", ImVec4(1.0f, 0.88f, 0.098f, 1.0f));
                drawTiming(timingData.driver, "Driver", ImVec4(0.263f, 0.388f, 0.847f, 1.0f));
                drawTiming(timingData.osRenderQueue, "RenderQueue", ImVec4(0.76f, 0.51f, 0.188f, 1.0f));
                drawTiming(timingData.gpuRender, "GpuRender", ImVec4(0.569f, 0.117f, 0.705f, 1.0f));

                // The bars are drawn without taking space
                ImGui::Dummy(ImVec2(maxWidth, 0.0f));

                ImGui::EndGroup();
                ImGui::PopStyleVar();
            };

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(itemSpacing.x, 0.0f));

            OverlayLine sepLine;
            if (horizontal)
            {
                sepLine.Label(" | ");
                measureLine(sepLine);

                for (const auto& line : lines)
                    sharedAscent = std::max(sharedAscent, lineAscent(line));
            }

            // Draw the overlay
            for (size_t i = 0; i < lines.size(); i++)
            {
                auto& line = lines[i];

                // A graph right after its text row stays with it
                const bool attached = line.graphData != nullptr && i > 0 && lines[i - 1].row == line.row - 1;

                if (i > 0)
                {
                    if (horizontal)
                    {
                        ImGui::SameLine(0.0f, 0.0f);

                        if (!attached)
                        {
                            drawLine(sepLine);
                            ImGui::SameLine(0.0f, 0.0f);
                        }
                    }
                    else
                    {
                        ImGui::Dummy(ImVec2(0.0f, attached ? itemSpacingY : rowSpacing));
                    }
                }

                if (line.graphData != nullptr)
                {
                    ImGui::PlotLines(
                        line.graphId, [](void* rb, int idx) -> float
                        { return static_cast<RingBuffer<float, plotWidth>*>(rb)->At(idx); }, line.graphData, plotWidth,
                        0, nullptr, 0.0f, line.graphMax, plotSize);
                }
                else if (line.lowLatency)
                {
                    drawLowLatency();
                }
                else
                {
                    drawLine(line);
                }
            }

            ImGui::PopStyleVar();

            if (gOverlayFont != nullptr)
                ImGui::PopFont();
            else
                ImGui::PopFontSize();
        }

        // Restore the style
        if (!config->OverlaysUseTheme.value_or_default())
            ImGui::PopStyleColor(5);
        else
            ImGui::PopStyleColor(2);

        // Get size for postioning
        overlaySize = ImGui::GetWindowSize();

        ImGui::End();

        ImGui::PopStyleVar(); // Rounding

        if (stylePushed)
            ImGui::PopStyleVar(7);

        // Where the overlay sits in the free space for each FpsOverlayPos, 0 left/top to 1 right/bottom
        static constexpr ImVec2 alignments[] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
                                                 { 1.0f, 1.0f }, { 0.5f, 0.0f }, { 0.5f, 1.0f } };

        const auto position = config->FpsOverlayPosition.value_or_default();
        const float alignX =
            position == FpsOverlayPos_Custom ? config->FpsOverlayPosX.value_or_default() : alignments[position].x;
        const float alignY =
            position == FpsOverlayPos_Custom ? config->FpsOverlayPosY.value_or_default() : alignments[position].y;

        // Prevent overlapping with splash message at the bottom
        auto freeHeight = io.DisplaySize.y - overlaySize.y;
        if (alignY > 0.5f && !config->DisableSplash.value_or_default() && now > splashStart && now < splashLimit)
            freeHeight -= splashSize.y;

        overlayPosition.x = std::round(std::max(0.0f, io.DisplaySize.x - overlaySize.x) * alignX);
        overlayPosition.y = std::round(std::max(0.0f, freeHeight) * alignY);
    }
}

void MenuCommon::RenderMainMenuHeaderMessages(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& menuResScale = ctx.menuResScale;
    auto& versionStatus = ctx.versionStatus;
    auto& currentVersionText = ctx.currentVersionText;

    if (!_showMipmapCalcWindow && !_showHudlessWindow && !ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow))
        ImGui::SetWindowFocus();

    if (config->MenuScale.has_value())
    {
        _selectedScale = ((int) (menuResScale * 10.0f)) - 4;
    }
    else
    {
        _selectedScale = 0;
    }

    if (versionStatus.completed)
    {
        if (versionStatus.updateAvailable && !versionStatus.latestTag.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(StatusWarn(), "Update available: %s (current %s)", versionStatus.latestTag.c_str(),
                               currentVersionText.c_str());

            if (!versionStatus.latestUrl.empty())
            {
                ImGui::SameLine();
                ImGui::TextLinkOpenURL("Open release page", versionStatus.latestUrl.c_str());
            }

            ImGui::Spacing();
        }
        else if (!versionStatus.error.empty())
        {
            LOG_ERROR("Version check failed: {0}", versionStatus.error);
            versionStatus.error.clear();

            // The status is copied from State every frame
            std::scoped_lock lock(state.versionCheckMutex);
            state.versionCheckError.clear();
        }
        // Disabled error message
        // else if (!versionStatus.error.empty())
        //{
        //    ImGui::Spacing();
        //    ImGui::TextColored(toneMapColor(ImVec4(1.f, 0.4f, 0.f, 1.f)), "%s", versionStatus.error.c_str());
        //    ImGui::Spacing();
        //}
    }

    if (state.nvngxIniDetected)
    {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, StatusError());
        ImGui::TextWrapped("nvngx.ini detected, please move over to using OptiScaler.ini and delete the old config");
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
}

void MenuCommon::RenderUpscalerStateMessage(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;
    auto& primaryGpu = *ctx.primaryGpu;

    // No active upscaler message
    if (currentFeature == nullptr || !currentFeature->IsInited())
    {
        ImGui::Spacing();

        if (config->UseHQFont.value_or_default())
            ImGui::PushFontSize(std::round(fontSize * menuResScale * 2.0f));
        else
            ImGui::SetWindowFontScale(menuResScale * 2.0f);

        if (state.nvngxExists || state.nvngxReplacement.has_value() ||
            (state.libxessExists || XeSSProxy::Module() != nullptr))
        {
            ImGui::Spacing();

            std::vector<std::string> upscalers;

            if (state.fsrHooks)
                upscalers.push_back("FSR");

            if (state.nvngxExists || state.nvngxReplacement.has_value() || primaryGpu.dlssCapable)
                upscalers.push_back("DLSS");

            if (state.libxessExists || XeSSProxy::Module() != nullptr)
                upscalers.push_back("XeSS");

            auto joined = upscalers | std::views::join_with(std::string { " or " });

            std::string joinedUpscalers(joined.begin(), joined.end());

            ImGui::PushTextWrapPos(0.0f);
            ImGui::Text("Please select %s as upscaler from game options and load a save game to enable Opti settings.\n"
                        "Upscalers don't always work in menus.",
                        joinedUpscalers.c_str());
            ImGui::PopTextWrapPos();

            if (config->UseHQFont.value_or_default())
                ImGui::PopFontSize();
            else
                ImGui::SetWindowFontScale(menuResScale);

            ImGui::Spacing();

            RenderDetectedCard(ctx);

            ImGui::Spacing();
        }
        else
        {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::Text("Can't find nvngx.dll and libxess.dll and FSR inputs\nUpscaling support will NOT work.");
            ImGui::PopTextWrapPos();
            ImGui::Spacing();

            if (config->UseHQFont.value_or_default())
                ImGui::PopFont();
            else
                ImGui::SetWindowFontScale(menuResScale);

            RenderDetectedCard(ctx);
        }
    }
    else if (currentFeature->IsFrozen())
    {
        ImGui::Spacing();

        if (config->UseHQFont.value_or_default())
            ImGui::PushFontSize(std::round(fontSize * menuResScale * 2.0f));
        else
            ImGui::SetWindowFontScale(menuResScale * 2.0f);

        ImGui::PushTextWrapPos(0.0f);
        ImGui::Text("%s active, but currently not used by the game\nPlease load into the game",
                    currentFeature->Name().c_str());
        ImGui::PopTextWrapPos();

        if (config->UseHQFont.value_or_default())
            ImGui::PopFont();
        else
            ImGui::SetWindowFontScale(menuResScale);
    }
}

static const char* ApiName(API api);

void MenuCommon::RenderActiveUpscalerSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;
    auto& primaryGpu = *ctx.primaryGpu;

    // UPSCALERS -----------------------------
    GnuUi::SectionHeader("Upscaling Pipeline");

    GetCurrentBackendInfo(state.api, currentBackend, &currentBackendName);

    std::string interceptedInput = ApiUpscalerInputName(state.currentInputApiName);
    if (interceptedInput.empty() || interceptedInput == "None")
        interceptedInput = "NVIDIA DLSS (Intercepted)";

    ImGui::Text("Game Call (Intercepted):");
    ImGui::SameLine(GnuUi::Px(220.0f));
    ImGui::TextColored(ThemeColor(MenuColor::White), "%s", interceptedInput.c_str());
    GnuUi::Help("The upscaler API the game is calling internally (e.g. DLSS, FSR, XeSS)");

    ImGui::Text("Active Target Backend:");
    ImGui::SameLine(GnuUi::Px(220.0f));
    ImGui::TextColored(ThemeColor(MenuColor::CheckOn), "%s", currentBackendName.c_str());
    GnuUi::Help("The actual upscaler algorithm rendering frames on your GPU");

    const bool usesDlssd = currentFeature != nullptr && currentFeature->GetUpscalerType() == Upscaler::DLSSD;

    ImGui::Text("Switch Target Upscaler:");
    ImGui::SameLine(GnuUi::Px(220.0f));

    ImGui::PushItemWidth(150.0f * menuResScale);

    if (usesDlssd)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(NameWithVersion(currentFeature).c_str());
    }
    else
    {
        switch (state.api)
        {
        case DX11:
            AddDx11Backends(currentBackend);
            break;

        case DX12:
            AddDx12Backends(currentBackend);
            break;

        default:
            AddVulkanBackends(currentBackend);
        }
    }

    ImGui::PopItemWidth();

    if (!usesDlssd)
    {
        ImGui::SameLine();
        const bool hasPendingChange = state.newBackend != Upscaler::Reset && state.newBackend != currentBackend;
        ImGui::BeginDisabled(!hasPendingChange);
        if (GnuUi::Button("Apply Upscaler", ImVec2(0.0f, 0.0f), hasPendingChange) && hasPendingChange)
            ApplyUpscalerSelection(state.api, state.newBackend);
        ImGui::EndDisabled();
        GnuUi::Help(hasPendingChange ? "Applies the newly selected upscaler backend"
                                     : "Select a different target upscaler above first");

        if (hasPendingChange)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Pending: Changing %s -> %s (Click 'Apply Upscaler' to activate)",
                               currentBackendName.c_str(), UpscalerDisplayName(state.newBackend).c_str());
        }
    }

    if (currentFeature != nullptr)
    {
        float rw = (float) currentFeature->RenderWidth();
        float ratio = rw > 0.0f ? (float) currentFeature->TargetWidth() / rw : 0.0f;
        ImGui::TextDisabled("Pipeline Resolution: %ux%u (Render) -> %ux%u (Display) [%.2fx Scale]%s",
                            currentFeature->RenderWidth(), currentFeature->RenderHeight(),
                            currentFeature->TargetWidth(), currentFeature->TargetHeight(), ratio,
                            currentFeature->DynamicResolution() ? " (DRS Active)" : "");
    }
    else
    {
        ImGui::TextDisabled("Pipeline Resolution: (Waiting for 3D frame rendering)");
    }

    if (primaryGpu.dlssCapable && !state.NVNGX_DLSS_Path.has_value())
    {
        ImGui::Spacing();
        ImGui::TextColored(StatusWarn(), "nvngx_dlss.dll not found, DLSS disabled!");
    }

    // Dx11 with Dx12
    if (state.api == DX11 && currentFeature->IsWithDx12())
    {
        ImGui::Spacing();
        if (auto ch = ScopedCollapsingHeader("Dx11 with Dx12 Settings"); ch.IsHeaderOpen())
        {
            ScopedIndent indent {};
            ImGui::Spacing();

            if (bool dontUseNTShared = config->DontUseNTShared.value_or_default();
                ImGui::Checkbox("Don't Use NTShared", &dontUseNTShared))
                config->DontUseNTShared = dontUseNTShared;

            ImGui::Spacing();
            ImGui::Spacing();
        }
    }

    if (state.api == Vulkan && currentFeature->IsWithDx12())
    {
        ImGui::Spacing();
        if (auto ch = ScopedCollapsingHeader("Vulkan with Dx12 Settings"); ch.IsHeaderOpen())
        {
            ScopedIndent indent {};
            ImGui::Spacing();

            if (bool inputsUseCopy = config->VulkanUseCopyForInputs.value_or_default();
                ImGui::Checkbox("Use CopyResource for Inputs", &inputsUseCopy))
                config->VulkanUseCopyForInputs = inputsUseCopy;

            if (bool outputUseCopy = config->VulkanUseCopyForOutput.value_or_default();
                ImGui::Checkbox("Use CopyResource for Output", &outputUseCopy))
                config->VulkanUseCopyForOutput = outputUseCopy;

            ImGui::Spacing();
            ImGui::Spacing();
        }
    }

    // UPSCALER SPECIFIC -----------------------------

    // XeSS -----------------------------
    if (currentBackend == Upscaler::XeSS && !usesDlssd)
    {
        ImGui::Spacing();
        if (auto ch = ScopedCollapsingHeader("XeSS Settings"); ch.IsHeaderOpen())
        {
            ScopedIndent indent {};
            ImGui::Spacing();

            const char* models[] = { "KPSS", "SPLAT", "MODEL_3", "MODEL_4", "MODEL_5", "MODEL_6" };
            auto configModes = config->NetworkModel.value_or_default();

            if (configModes < 0 || configModes > 5)
                configModes = 0;

            const char* selectedModel = models[configModes];

            if (ImGui::BeginCombo("Network Models", selectedModel))
            {
                for (int n = 0; n < 6; n++)
                {
                    if (ImGui::Selectable(models[n], (config->NetworkModel.value_or_default() == n)))
                    {
                        config->NetworkModel = n;
                        state.newBackend = currentBackend;
                        MARK_ALL_BACKENDS_CHANGED();
                    }
                }

                ImGui::EndCombo();
            }
            ShowTooltip("Likely doesn't do much");

            if (bool dbg = state.xessDebug; ImGui::Checkbox("Dump (Shift+Del)", &dbg))
                state.xessDebug = dbg;

            ImGui::SameLine(0.0f, 6.0f);
            int dbgCount = state.xessDebugFrames;

            ImGui::PushItemWidth(95.0f * menuResScale);
            if (ImGui::InputInt("frames", &dbgCount))
            {
                if (dbgCount < 4)
                    dbgCount = 4;
                else if (dbgCount > 999)
                    dbgCount = 999;

                state.xessDebugFrames = dbgCount;
            }

            ImGui::PopItemWidth();

            ImGui::Spacing();
            ImGui::Spacing();
        }
    }

    constexpr auto fsr3DebugViewTooltip = "Top left: Dilated Motion Vectors\n"
                                          "Top middle: Protected Areas\n"
                                          "Top right: Dilated Depth\n"
                                          "Middle: Upscaled frame\n"
                                          "Bottom left: Disocclusion mask\n"
                                          "Bottom middle: Reactiveness\n"
                                          "Bottom right: Detail Protection Takedown";

    // FFX -----------------
    if (!usesDlssd && (currentBackend == Upscaler::FFX || currentBackend == Upscaler::FFX_on12))
    {
        const auto customName = SelectedCustom(currentBackend, state.api);
        const auto customUpscaler = SelectedCustomFfx(customName, state.api);
        auto& upscalerIndex = config->FfxUpscalerIndexFor(customName);

        // A custom upscaler only has a list once it got loaded
        std::string activeFsrVersionLabel;
        if (auto versions = customName.empty()          ? GetFfxVersionList(currentBackend, state.api)
                            : customUpscaler != nullptr ? &customUpscaler->versions
                                                        : nullptr;
            versions != nullptr && !versions->names.empty())
        {
            ImGui::Spacing();

            const int ffxIndex = upscalerIndex.value_or_default();
            auto formatFfxLabel = [&](int idx) -> std::string
            {
                if (idx < 0 || idx >= static_cast<int>(versions->names.size()))
                    return "";

                return EnsureFsrPrefix(FormatFsrDisplayLabel(versions->names[idx], versions->names));
            };

            auto currentName = formatFfxLabel(ffxIndex);
            activeFsrVersionLabel = currentName;

            const auto ordered = FfxVersionsNewestFirst(*versions);
            const int newestIdx = !ordered.empty() ? ordered[0] : -1;

            ImGui::PushItemWidth(190.0f * menuResScale);

            if (ImGui::BeginCombo("FFX Upscaler", currentName.c_str()))
            {
                for (auto n : ordered)
                {
                    const auto itemName = formatFfxLabel(n);
                    if (ImGui::Selectable(StrFmt("%s##%d", itemName.c_str(), n).c_str(), ffxIndex == n) &&
                        ffxIndex != n)
                    {
                        upscalerIndex = n;
                        ApplyUpscalerSelection(state.api, currentBackend);
                    }

                    if (n == newestIdx)
                    {
                        auto& style = ImGui::GetStyle();
                        ImGui::SameLine();
                        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() -
                                                                                  style.WindowPadding.x -
                                                                                  ImGui::CalcTextSize("Latest").x));
                        ImGui::TextDisabled("Latest");
                    }
                }

                ImGui::EndCombo();
            }

            ImGui::PopItemWidth();

            ShowTooltip("List of upscalers reported by FFX SDK");
        }

        auto majorFsrVersion = currentFeature != nullptr ? currentFeature->Version().major : 0;

        if (majorFsrVersion >= 4)
        {
            ImGui::Spacing();

            // Colorspaces
            const char* colorSpaces[] = { "Linear (Default)", "Non-Linear", "Non-Linear sRGB", "Non-Linear PQ" };
            int currentColorSpace = 0;
            if (config->FsrNonLinearPQ.value_or_default())
                currentColorSpace = 3;
            else if (config->FsrNonLinearSRGB.value_or_default())
                currentColorSpace = 2;
            else if (config->FsrNonLinearColorSpace.value_or_default())
                currentColorSpace = 1;

            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::Combo("Input Color Space", &currentColorSpace, colorSpaces, IM_ARRAYSIZE(colorSpaces)))
            {
                bool isSrgb = (currentColorSpace == 2);
                bool isPq = (currentColorSpace == 3);

                config->FsrNonLinearSRGB = isSrgb;
                config->FsrNonLinearPQ = isPq;

                if (isSrgb || isPq)
                {
                    config->FsrNonLinearColorSpace.set_volatile_value(true);
                }
                else if (currentColorSpace == 1) // Just non-Linear
                {
                    config->FsrNonLinearColorSpace = true;
                }
                else // Linear
                {
                    config->FsrNonLinearColorSpace = false;
                }

                state.newBackend = currentBackend;
                MARK_ALL_BACKENDS_CHANGED();
            }
            ShowTooltip("Select the input color space that the game uses.\n"
                        "Non-Linear / sRGB: Might improve FSR4 upscaling quality, might increase ghosting.\n"
                        "PQ: Rarest, might increase ghosting and break lights.");

            // FSR 4 Presets
            const char* presets[] = {
                "Default", "Preset 0", "Preset 1", "Preset 2", "Preset 3", "Preset 4", "Preset 5"
            };
            int currentPresetIdx = config->Fsr4Preset.has_value() ? config->Fsr4Preset.value() + 1 : 0;

            if (currentPresetIdx < 0 || currentPresetIdx >= IM_ARRAYSIZE(presets))
                currentPresetIdx = 0;

            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::Combo("FSR4 Preset", &currentPresetIdx, presets, IM_ARRAYSIZE(presets)))
            {
                if (currentPresetIdx == 0)
                    config->Fsr4Preset.reset();
                else
                    config->Fsr4Preset = currentPresetIdx - 1;

                state.newBackend = currentBackend;
                MARK_ALL_BACKENDS_CHANGED();
            }
            ShowTooltip("Each internal FSR4 preset is tuned for a specific resolution.\n"
                        "Selecting an FSR4 preset won't change the in-game\nupscaler preset!!!\n\n"
                        "Preset 0 is meant for FSR Native AA\n"
                        "Preset 1 is meant for Quality/Ultra Quality\n"
                        "Preset 2 is meant for Balanced\n"
                        "Preset 3 is meant for Performance\n"
                        "Preset 4 is meant for DRS\n"
                        "Preset 5 is meant for Ultra Performance");

            // Display the active preset right next to the combo box instead of using a table
            // The active preset can be left over from another module, so a custom one checks its own hook
            ImGui::SameLine();
            if (customUpscaler != nullptr && !FSR4Presets::IsModuleHooked(customUpscaler->module.dll))
                ImGui::TextDisabled("(Failed to hook)");
            else if (state.currentFsr4Preset.has_value())
                ImGui::TextDisabled("(Active: %d)", state.currentFsr4Preset.value());
            else if (FSR4Presets::IsAnyModuleHooked())
                ImGui::TextColored(StatusWarn(), "(Potential FSR3 fallback)");
            else
                ImGui::TextDisabled("(Failed to hook)");

            // FSR 4 Models of the module running the selected upscaler, only listed when the GPU can run more than one
            HMODULE upscalerModule = nullptr;
            if (customUpscaler != nullptr)
                upscalerModule = customUpscaler->module.dll;
            else if (auto versions = GetFfxVersionList(currentBackend, state.api);
                     versions != nullptr && config->FfxUpscalerIndex.value_or_default() >= 0 &&
                     config->FfxUpscalerIndex.value_or_default() < versions->ids.size())
            {
                auto versionId = versions->ids[config->FfxUpscalerIndex.value_or_default()];

                if (versions == &state.ffxUpscalerVersionsDx12)
                    upscalerModule = FfxApiProxy::UpscalerModule(versionId);
                else if (versions == &state.ffxUpscalerVersionsVk)
                    upscalerModule = FfxApiProxy::UpscalerModuleVk(versionId);
            }

            if (auto models = FSR4Models::SelectableModels(upscalerModule); !models.empty())
            {
                auto& selectedModel = config->Fsr4Model;
                const std::string selectedName =
                    selectedModel.has_value() ? FormatFsr4ModelLabel(activeFsrVersionLabel, selectedModel.value())
                                              : "Auto";
                bool modelChanged = false;

                ImGui::SetNextItemWidth(210.0f * menuResScale);
                if (ImGui::BeginCombo("FSR4 Model", selectedName.c_str()))
                {
                    if (ImGui::Selectable("Auto", !selectedModel.has_value()) && selectedModel.has_value())
                    {
                        selectedModel.reset();
                        modelChanged = true;
                    }

                    for (auto model : models)
                    {
                        const std::string modelLabel = FormatFsr4ModelLabel(activeFsrVersionLabel, model);
                        if (ImGui::Selectable(StrFmt("%s##%d", modelLabel.c_str(), static_cast<int>(model)).c_str(),
                                              selectedModel == model) &&
                            selectedModel != model)
                        {
                            selectedModel = model;
                            modelChanged = true;
                        }
                    }

                    ImGui::EndCombo();
                }

                if (modelChanged)
                {
                    state.newBackend = currentBackend;
                    MARK_ALL_BACKENDS_CHANGED();
                }

                ShowTooltip("FSR 4 network to run.\n"
                            "Auto lets FFX pick the best one the GPU supports.");

                ImGui::SameLine();
                if (auto activeModel = FSR4Models::ActiveModel(upscalerModule))
                {
                    const std::string activeLabel = FormatFsr4ModelLabel(activeFsrVersionLabel, *activeModel);
                    ImGui::TextDisabled("(Active: %s)", activeLabel.c_str());
                }
                else
                    ImGui::TextColored(StatusWarn(), "(Potential FSR3 fallback)");
            }

            float fsr4BudgetMs = config->Fsr4MaxGpuMs.value_or_default();
            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::SliderFloat("FSR4 GPU Budget (ms)", &fsr4BudgetMs, 0.0f, 12.0f,
                                   fsr4BudgetMs > 0.0f ? "%.1f ms" : "Off", ImGuiSliderFlags_AlwaysClamp))
            {
                config->Fsr4MaxGpuMs = fsr4BudgetMs;
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
                config->SaveIni();
            GnuUi::HelpWithLiveAdvice(
                "Automatically steps down FSR 4 model/preset when average upscaler GPU pass exceeds this budget, and steps back up when headroom returns (0 = Off).",
                [&]() -> std::string
                {
                    const double gpuMs = state.lastUpscalerGpuMs;
                    if (fsr4BudgetMs <= 0.0f)
                    {
                        return gpuMs > 0.0
                                   ? std::format("Live output: Off. Upscaler GPU pass is {:.2f} ms; set a budget around 2.5-4.0 ms to auto-scale FSR4 cost under heavy load.",
                                                 gpuMs)
                                   : "Live output: Off. Recommended when using native FP8/INT8 without automatic model step-downs.";
                    }
                    if (gpuMs <= 0.0)
                        return std::format("Live output: Budget {:.1f} ms armed (waiting for GPU pass samples).",
                                           fsr4BudgetMs);
                    if (gpuMs > fsr4BudgetMs * 1.05)
                        return std::format("Live output: Upscaler pass {:.2f} ms exceeds {:.1f} ms budget -> stepping down quality, or raise budget if visuals matter more.",
                                           gpuMs, fsr4BudgetMs);
                    if (gpuMs < fsr4BudgetMs * 0.72)
                        return std::format("Live output: Upscaler pass {:.2f} ms has wide headroom under {:.1f} ms (auto-step-up active when recovering).",
                                           gpuMs, fsr4BudgetMs);
                    return std::format("Live output: Upscaler pass {:.2f} ms tracking within {:.1f} ms budget.",
                                       gpuMs, fsr4BudgetMs);
                });
        }

        if (majorFsrVersion >= 3)
        {
            ImGui::Spacing();

            bool debugView = config->FsrDebugView.value_or_default();
            if (ImGui::Checkbox("Upscaler Debug View", &debugView))
            {
                config->FsrDebugView = debugView;

                // FSR 4's debug view requires backend reinit
                if (majorFsrVersion > 3)
                {
                    state.newBackend = currentBackend;
                    MARK_ALL_BACKENDS_CHANGED();
                }
            }

            if (majorFsrVersion > 3)
            {
                ShowTooltip("Top left: Dilated Motion Vectors\n"
                            "Top right: Predicted Blend Factor");
            }
            else
            {
                ShowTooltip(fsr3DebugViewTooltip);
            }

            if (majorFsrVersion > 3)
            {
                ImGui::SameLine(0.0f, 20.0f * menuResScale);
                bool fsr4wm = config->Fsr4EnableWatermark.value_or_default();
                if (ImGui::Checkbox("Watermark", &fsr4wm))
                {
                    LOG_DEBUG("FSR4 Watermark set to {}", fsr4wm);
                    config->Fsr4EnableWatermark = fsr4wm;
                    Util::SetFlagEnvVar(L"MLSR-WATERMARK", fsr4wm);

                    // The driver reads the variable on context creation
                    state.newBackend = currentBackend;
                    MARK_ALL_BACKENDS_CHANGED();
                }
            }
        }

        if (currentFeature != nullptr && currentFeature->Version() >= feature_version { 3, 1, 1 } &&
            currentFeature->Version() < feature_version { 4, 0, 0 })
        {
            ImGui::Spacing();

            if (currentFeature != nullptr)
            {
                ImGui::Text("FSR 3.1 Presets:");

                ImGui::SameLine(0.0f, 6.0f);

                // This will be applied by default
                if (ImGui::Button("Stability"))
                {
                    auto const scaleRatioX =
                        (float) currentFeature->TargetWidth() / (float) currentFeature->RenderWidth();
                    auto const scaleRatioY =
                        (float) currentFeature->TargetHeight() / (float) currentFeature->RenderHeight();
                    auto const scaleRatio = std::max(scaleRatioX, scaleRatioY);

                    config->FsrVelocity = 0.5f;
                    config->FsrReactiveScale = 0.25f;

                    config->FsrShadingScale.reset();
                    config->FsrAccAddPerFrame.reset();
                    config->FsrMinDisOccAcc.reset();
                    config->FsrShadingScale.set_volatile_value(0.5f / scaleRatio);
                    config->FsrAccAddPerFrame.set_volatile_value(scaleRatio / 10.0f);
                    config->FsrMinDisOccAcc.set_volatile_value(scaleRatio / 20.0f);
                }

                ImGui::SameLine(0.0f, 6.0f);

                if (ImGui::Button("Motion"))
                {
                    auto const scaleRatioX =
                        (float) currentFeature->TargetWidth() / (float) currentFeature->RenderWidth();
                    auto const scaleRatioY =
                        (float) currentFeature->TargetHeight() / (float) currentFeature->RenderHeight();
                    auto const scaleRatio = std::max(scaleRatioX, scaleRatioY);

                    config->FsrVelocity = 1.0f;
                    config->FsrReactiveScale = 0.5f;

                    config->FsrShadingScale.reset();
                    config->FsrAccAddPerFrame.reset();
                    config->FsrMinDisOccAcc.reset();
                    config->FsrShadingScale.set_volatile_value(1.0f / scaleRatio);
                    config->FsrAccAddPerFrame.set_volatile_value(scaleRatio / 10.0f);
                    config->FsrMinDisOccAcc.set_volatile_value(scaleRatio / 20.0f);
                }

                ImGui::SameLine(0.0f, 6.0f);

                if (ImGui::Button("Default"))
                {
                    config->FsrVelocity = 1.0f;
                    config->FsrReactiveScale = 1.0f;
                    config->FsrShadingScale = 1.0f;
                    config->FsrAccAddPerFrame = 0.333f;
                    config->FsrMinDisOccAcc = -0.333f;
                }
            }

            ImGui::Spacing();

            if (auto ch = ScopedCollapsingHeader("FSR 3 Upscaler Manual Tuning"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};
                ImGui::Spacing();
                ImGui::Spacing();

                ImGui::PushItemWidth(220.0f * menuResScale);

                float velocity = config->FsrVelocity.value_or_default();
                if (ImGui::SliderFloat("Velocity Factor", &velocity, 0.00f, 1.0f, "%.2f"))
                    config->FsrVelocity = velocity;

                ShowTooltip("Value of 0.0f can improve temporal stability of bright pixels\n"
                            "Lower values are more stable with ghosting\n"
                            "Higher values are more pixelly, but less ghosting");

                if (currentFeature->Version() >= feature_version { 3, 1, 4 })
                {
                    // Reactive Scale
                    float reactiveScale = config->FsrReactiveScale.value_or_default();
                    if (ImGui::SliderFloat("Reactive Scale", &reactiveScale, 0.0f, 1.0f, "%.3f"))
                        config->FsrReactiveScale = reactiveScale;

                    ShowTooltip("Meant for development purpose to test if\n"
                                "writing a larger value to reactive mask, reduces ghosting.");

                    // Shading Scale
                    float shadingScale = config->FsrShadingScale.value_or_default();
                    if (ImGui::SliderFloat("Shading Scale", &shadingScale, 0.0f, 1.0f, "%.3f"))
                        config->FsrShadingScale = shadingScale;

                    ShowTooltip("Increasing this scales FSR3.1 computed shading\n"
                                "change value at read to have higher reactiveness.");

                    // Accumulation Added Per Frame
                    float accAddPerFrame = config->FsrAccAddPerFrame.value_or_default();
                    if (ImGui::SliderFloat("Acc. Added Per Frame", &accAddPerFrame, 0.0f, 1.0f, "%.3f"))
                        config->FsrAccAddPerFrame = accAddPerFrame;

                    ShowTooltip("Corresponds to amount of accumulation added per frame\n"
                                "at pixel coordinate where disocclusion occured or when\n"
                                "reactive mask value is > 0.0f. Decreasing this and \n"
                                "drawing the ghosting object (IE no mv) to reactive mask \n"
                                "with value close to 1.0f can decrease temporal ghosting.\n"
                                "Decreasing this could result in more thin feature pixels flickering.");

                    // Min Disocclusion Accumulation
                    float minDisOccAcc = config->FsrMinDisOccAcc.value_or_default();
                    if (ImGui::SliderFloat("Min. Disocclusion Acc.", &minDisOccAcc, -1.0f, 1.0f, "%.3f"))
                        config->FsrMinDisOccAcc = minDisOccAcc;

                    ShowTooltip("Increasing this value may reduce white pixel temporal\n"
                                "flickering around swaying thin objects that are disoccluding \n"
                                "one another often. Too high value may increase ghosting.");
                }

                ImGui::PopItemWidth();

                ImGui::Spacing();
                ImGui::Spacing();
            }
        }
    }

    // FSR 3.1 Dx11 -----------------
    if (!usesDlssd && currentBackend == Upscaler::FSR31)
    {
        ImGui::Spacing();

        bool debugView = config->FsrDebugView.value_or_default();
        if (ImGui::Checkbox("Upscaler Debug View", &debugView))
            config->FsrDebugView = debugView;

        ShowTooltip(fsr3DebugViewTooltip);
    }

    // DLSS -----------------
    if ((config->DLSSEnabled.value_or_default() &&
         (currentBackend == Upscaler::DLSS || currentBackend == Upscaler::DLSS_on12) &&
         currentFeature != nullptr && currentFeature->Version().major > 2) ||
        usesDlssd)
    {
        ImGui::Spacing();

        auto overridden = usesDlssd ? state.dlssdPresetsOverriddenExternally : state.dlssPresetsOverriddenExternally;

        if (overridden)
        {
            ImGui::TextColored(StatusWarn(), "Presets are overridden externally");
            ShowTooltip("This usually happens due to using tools\n"
                        "such as Nvidia App or Nvidia Inspector");
            // ImGui::Text("Selecting setting below will disable that external override\n"
            //             "but you need to Save Settings and restart the game");

            ImGui::Spacing();
        }

        if (usesDlssd)
        {
            if (bool pOverride = config->DLSSDRenderPresetOverride.value_or_default();
                ImGui::Checkbox("Render Presets Override", &pOverride))
                config->DLSSDRenderPresetOverride = pOverride;

            ShowTooltip("Each render preset has it strengths and weaknesses\n"
                        "Override to potentially improve image quality\n"
                        "Press apply after enable/disable");

            /*
            auto currentPresetIndex = GetPresetIndex(currentFeature, true);

            if (currentPresetIndex == 0)
                ImGui::Text("Current Preset: Default");
            else
                ImGui::Text("Current Preset: %c", 64 + currentPresetIndex);
            */

            ImGui::BeginDisabled(!config->DLSSDRenderPresetOverride.value_or_default() /*|| overridden*/);
            ImGui::PushItemWidth(135.0f * menuResScale);

            AddDLSSDRenderPreset("Override Preset", &comboPreset);

            ImGui::PopItemWidth();
            ImGui::EndDisabled();
        }
        else
        {
            if (bool pOverride = config->RenderPresetOverride.value_or_default();
                ImGui::Checkbox("Render Presets Override", &pOverride))
                config->RenderPresetOverride = pOverride;

            ShowTooltip("Each render preset has it strengths and weaknesses\n"
                        "Override to potentially improve image quality\n"
                        "Press Apply after enable/disable");

            /*
            auto currentPresetIndex = GetPresetIndex(currentFeature, false);

            if (currentPresetIndex == 0)
                ImGui::Text("Current Preset: Default");
            else
                ImGui::Text("Current Preset: %c", 64 + currentPresetIndex);
            */

            ImGui::BeginDisabled(!config->RenderPresetOverride.value_or_default() /*|| overridden*/);

            ImGui::PushItemWidth(135.0f * menuResScale);

            AddDLSSRenderPreset("Override Preset", &comboPreset);

            ImGui::PopItemWidth();
            ImGui::EndDisabled();
        }

        ImGui::SameLine(0.0f, 6.0f);

        if (ImGui::Button("Apply Changes"))
        {
            LOG_DEBUG("Applying DLSS/DLSSD preset override changes, preset index: {}", comboPreset.value_or_default());

            if (usesDlssd)
            {
                config->DLSSDRenderPresetForAll = comboPreset.value_or_default();
                state.newBackend = Upscaler::DLSSD;
            }
            else
            {
                config->RenderPresetForAll = comboPreset.value_or_default();
                state.newBackend = currentBackend;
            }

            MARK_ALL_BACKENDS_CHANGED();
        }

        ImGui::Spacing();

        if (auto ch = ScopedCollapsingHeader(usesDlssd ? "Advanced DLSSD Settings" : "Advanced DLSS Settings");
            ch.IsHeaderOpen())
        {
            ScopedIndent indent {};
            ImGui::Spacing();

            bool appIdOverride = config->UseGenericAppIdWithDlss.value_or_default();
            if (ImGui::Checkbox("Use Generic App Id with DLSS", &appIdOverride))
                config->UseGenericAppIdWithDlss = appIdOverride;

            ShowTooltip("Use generic appid with NGX\n"
                        "Fixes OptiScaler preset override not working with certain games\n"
                        "Requires a game restart");

            ImGui::BeginDisabled(!config->RenderPresetOverride.value_or_default() || overridden);
            ImGui::Spacing();
            ImGui::PushItemWidth(135.0f * menuResScale);

            if (usesDlssd)
            {
                AddDLSSDRenderPreset("DLAA Preset", &config->DLSSDRenderPresetDLAA);
                AddDLSSDRenderPreset("UltraQ Preset", &config->DLSSDRenderPresetUltraQuality);
                AddDLSSDRenderPreset("Quality Preset", &config->DLSSDRenderPresetQuality);
                AddDLSSDRenderPreset("Balanced Preset", &config->DLSSDRenderPresetBalanced);
                AddDLSSDRenderPreset("Perf Preset", &config->DLSSDRenderPresetPerformance);
                AddDLSSDRenderPreset("UltraP Preset", &config->DLSSDRenderPresetUltraPerformance);
            }
            else
            {
                AddDLSSRenderPreset("DLAA Preset", &config->RenderPresetDLAA);
                AddDLSSRenderPreset("UltraQ Preset", &config->RenderPresetUltraQuality);
                AddDLSSRenderPreset("Quality Preset", &config->RenderPresetQuality);
                AddDLSSRenderPreset("Balanced Preset", &config->RenderPresetBalanced);
                AddDLSSRenderPreset("Perf Preset", &config->RenderPresetPerformance);
                AddDLSSRenderPreset("UltraP Preset", &config->RenderPresetUltraPerformance);
            }
            ImGui::PopItemWidth();
            ImGui::EndDisabled();

            ImGui::Spacing();
            ImGui::Spacing();
        }
    }
}

// Draws a line wherever an integer slider switches to the next step, so it's visible where to click
static void DrawSliderStepMarks(const ImVec2& framePos, float frameWidth, float frameHeight, int stepCount)
{
    if (stepCount < 2)
        return;

    constexpr float grabPadding = 2.0f; // Hardcoded in ImGui as well
    const float sliderSize = frameWidth - grabPadding * 2.0f;
    const float grabSize =
        std::min(std::max(sliderSize / (float) stepCount, ImGui::GetStyle().GrabMinSize), sliderSize);
    const float firstGrabCenter = framePos.x + grabPadding + grabSize * 0.5f;
    const float grabTravel = (sliderSize - grabSize) / (float) (stepCount - 1);
    const float inset = frameHeight * 0.2f;
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text, 0.35f);
    auto drawList = ImGui::GetWindowDrawList();

    for (int step = 1; step < stepCount; step++)
    {
        // Snapped to the pixel grid to keep the 1 px line sharp, AddLine already centers it on the pixel
        const float x = std::floor(firstGrabCenter + grabTravel * ((float) step - 0.5f));
        drawList->AddLine(ImVec2(x, framePos.y + inset), ImVec2(x, framePos.y + frameHeight - inset), color);
    }
}

// Integer slider over [0, stepCount) with step marks and stepName(step) as the shown text
// Clicking a step applies it right away, while dragging only applies the step it's released on,
// so switching e.g. from Off to 4X doesn't go through every mode in between
// Returns true when step got changed
static bool RenderStepSlider(const char* label, int& step, int stepCount,
                             const std::function<std::string(int)>& stepName)
{
    // Step under the grab during a drag, -1 when not dragging
    auto storage = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetID(label);
    const int draggedStep = storage->GetInt(id, -1);
    int shownStep = draggedStep >= 0 ? draggedStep : step;

    const ImVec2 sliderPos = ImGui::GetCursorScreenPos();
    const float sliderWidth = ImGui::CalcItemWidth();
    const float sliderHeight = ImGui::GetFrameHeight();
    ImGui::SliderInt(label, &shownStep, 0, stepCount - 1, stepName(shownStep).c_str(), ImGuiSliderFlags_NoInput);
    DrawSliderStepMarks(sliderPos, sliderWidth, sliderHeight, stepCount);

    // The click itself moves the grab on the activation frame, that's the only change applied immediately
    const bool apply = (ImGui::IsItemActivated() || ImGui::IsItemDeactivated()) && shownStep != step;

    if (ImGui::IsItemActive())
        storage->SetInt(id, shownStep);
    else if (draggedStep >= 0)
        storage->SetInt(id, -1);

    if (!apply)
        return false;

    step = shownStep;
    return true;
}

// Slider for overriding the game's FG ratio: Off, Default (no override), 2X, 3X... up to maxInterpolationCount
static bool RenderRatioOverrideSlider(const char* label, CustomOptional<int, NoDefault>& setting,
                                      int maxInterpolationCount)
{
    // 0 = Off, 1 = Default, 2+ = ratio (interpolated frame count + 1)
    int index = 1;
    if (setting.has_value())
        index = setting.value() == 0 ? 0 : std::min(setting.value(), maxInterpolationCount) + 1;

    auto stepName = [](int step) -> std::string
    {
        return step == 0 ? "Off" : step == 1 ? "Default" : std::format("{}X", step);
    };

    if (!RenderStepSlider(label, index, maxInterpolationCount + 2, stepName))
        return false;

    if (index == 1)
        setting.reset();
    else
        setting = index == 0 ? 0 : index - 1;

    return true;
}

static void RenderSharedDynamicFGControls(float menuResScale, const char* idSuffix, IFGFeature* fgOutput)
{
    auto* config = Config::Instance();
    auto& state = State::Instance();

    bool dynamicFg = config->FGDynamicFG.value_or_default();
    const std::string enableLabel = std::string("Dynamic FG (2X <-> 1X)") + idSuffix;
    if (GnuUi::Checkbox(enableLabel.c_str(), &dynamicFg))
    {
        config->FGDynamicFG = dynamicFg;
        if (!dynamicFg)
            state.adfgClamped = false;
        config->SaveIni();
    }
    GnuUi::HelpWithLiveAdvice(
        "Modulates frame generation between active multipliers and 1X passthrough around your target FPS and Min Base FPS latency floor.",
        [fgOutput, dynamicFg, &state, config]() -> std::string
        {
            const auto fs = FrameStats::Compute();
            const double baseFps = state.lastFGFrameTime > 0.0 ? (1000.0 / state.lastFGFrameTime) : 0.0;
            const UINT interp = fgOutput ? fgOutput->GetInterpolatedFrameCount() : 0u;
            if (!dynamicFg)
            {
                return fs.samples >= 30 && baseFps > 0.0
                           ? std::format("Live output: Off. Base ~{:.1f} FPS | Displayed {:.1f} FPS. Enable to drop FG automatically when headroom isn't needed or base FPS dips.",
                                         baseFps, fs.avgFps)
                           : "Live output: Off. Enable to drop to 1X automatically when FPS limit is met or base FPS dips below the floor.";
            }
            if (state.adfgClamped)
                return std::format("Live output: Clamped (Base ~{:.1f} FPS < {:.0f} FPS floor) — protecting responsiveness by stepping FG down.",
                                   baseFps, config->FGMinBaseFps.value_or_default());
            if (interp == 0)
                return std::format("Live output: 1X passthrough active (Base ~{:.1f} FPS, Displayed {:.1f} FPS).",
                                   baseFps, fs.samples >= 30 ? fs.avgFps : 0.0f);
            return std::format("Live output: {}X active (Base ~{:.1f} FPS | Displayed {:.1f} FPS).", interp + 1u,
                               baseFps, fs.samples >= 30 ? fs.avgFps : 0.0f);
        });

    if (!dynamicFg)
        return;

    float targetFps = config->FGDynamicTargetFps.value_or_default();
    ImGui::SetNextItemWidth(150.0f * menuResScale);
    const std::string targetLabel = std::string("Dynamic Target FPS") + idSuffix;
    if (ImGui::SliderFloat(targetLabel.c_str(), &targetFps, 0.0f, 360.0f,
                           targetFps > 0.0f ? "%.0f FPS" : "Auto (Limit/VRR)", ImGuiSliderFlags_AlwaysClamp))
    {
        config->FGDynamicTargetFps = targetFps >= 10.0f ? targetFps : 0.0f;
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
        config->SaveIni();
    GnuUi::HelpWithLiveAdvice(
        "Target displayed FPS for Dynamic FG (0 = OptiScaler Framerate Limit, or just under display refresh rate for VRR).",
        [targetFps]() -> std::string
        {
            const auto fs = FrameStats::Compute();
            if (targetFps <= 0.0f)
            {
                return refreshRate > 0
                           ? std::format("Live output: Auto targeting ~{} Hz VRR ceiling (current avg {:.1f} FPS).",
                                         refreshRate, fs.samples >= 30 ? fs.avgFps : 0.0f)
                           : "Live output: Auto targeting FPS limit / display refresh.";
            }
            if (fs.samples >= 30 && fs.avgFps > targetFps * 1.03f)
                return std::format("Live output: Displayed {:.1f} FPS already above {:.0f} FPS target — 1X passthrough saves latency.",
                                   fs.avgFps, targetFps);
            return std::format("Live output: Aiming for {:.0f} FPS (displayed avg {:.1f} FPS).", targetFps,
                               fs.samples >= 30 ? fs.avgFps : 0.0f);
        });

    ImGui::SameLine(0.0f, 12.0f);
    float minBaseFps = config->FGMinBaseFps.value_or_default();
    ImGui::SetNextItemWidth(150.0f * menuResScale);
    const std::string guardLabel = std::string("Min Base FPS") + idSuffix;
    if (ImGui::SliderFloat(guardLabel.c_str(), &minBaseFps, 0.0f, 90.0f,
                           minBaseFps > 0.0f ? "%.0f FPS" : "Off", ImGuiSliderFlags_AlwaysClamp))
    {
        config->FGMinBaseFps = minBaseFps;
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
        config->SaveIni();
    GnuUi::HelpWithLiveAdvice(
        "Drops FG above 1X if native base frame rate stays below this floor (recommended: 45 FPS; lower to 35-40 FPS for heavy single-player, raise to 55-60 FPS for twitch shooters).",
        [minBaseFps, &state]() -> std::string
        {
            const double baseFps = state.lastFGFrameTime > 0.0 ? (1000.0 / state.lastFGFrameTime) : 0.0;
            if (minBaseFps <= 0.0f)
                return "Live output: Floor disabled. Raise to 40-50 FPS to prevent floaty input when base FPS drops.";
            if (baseFps > 0.0 && baseFps < minBaseFps)
                return std::format("Live output: Base ~{:.1f} FPS is below {:.0f} FPS floor -> clamping to 1X for responsiveness. Lower floor or reduce upscaler res/settings.",
                                   baseFps, minBaseFps);
            return baseFps > 0.0
                       ? std::format("Live output: Base ~{:.1f} FPS safely above {:.0f} FPS floor.", baseFps, minBaseFps)
                       : std::format("Live output: Floor armed at {:.0f} FPS.", minBaseFps);
        });
}

void MenuCommon::RenderFrameGenerationSelection(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& menuResScale = ctx.menuResScale;
    auto& primaryGpu = *ctx.primaryGpu;

    /// FG INPUTS

    static std::vector<MenuOption<FGInput>> inputOptions;
    inputOptions.clear();

    // clang-format off

    inputOptions = {
        { FGInput::NoFG, "None" },
        { FGInput::Upscaler, "OptiFG (Upscaler)",
            "Upscaler must be enabled\n\nCan be used with any FG Output, but might be imperfect with some\nTo prevent UI glitching, HUDfix required" },
        { FGInput::DLSSG, "DLSSG via Streamline",
            "Can be used with any FG Output\n\nRequires enabling DLSS-FG in game settings\nSupports HUDless out of the box\n\nLimited to games that use Streamline" },
        { FGInput::NvngxFG, "DLSSG via Nvngx",
            "Limited to variants of FSR FG\n\nRequires enabling DLSS-FG in game settings\nSupports HUDless out of the box\nUses Streamline swapchain for pacing" },
        { FGInput::FSRFG, "FSR 3.1 FG",
            "Can be used with any FG Output\n\nRequires enabling FSR-FG in game settings\nSupports HUDless out of the box" },
        { FGInput::FSRFG30, "FSR 3.0 FG",
            "Can be used with any FG Output\n\nRequires enabling FSR-FG in game settings\nSupports HUDless out of the box" },
        { FGInput::XeFG, "XeFG",
            "Can be used with any FG Output\n\nRequires enabling XeSS-FG in game settings\nSupports HUDless out of the box" }
    };

    // clang-format on

    auto constexpr nvngxInputIndex = (uint32_t) FGInput::NvngxFG;

    // XeFG input requirements
    auto constexpr xefgInputIndex = (uint32_t) FGInput::XeFG;
    inputOptions[xefgInputIndex].set_disabled(state.swapchainApi != API::DX12, "Unsupported API");

    // OptiFG requirements
    auto constexpr optiFgIndex = (uint32_t) FGInput::Upscaler;
    // FSR FG's Vulkan dll is loaded with the device
    if (state.swapchainApi != API::Vulkan && !inputOptions[optiFgIndex].disabled &&
        state.activeFgOutput == FGOutput::FSRFG && !FfxApiProxy::IsFGReady() && !ffxInitTried)
    {
        ffxInitTried = true;
        FfxApiProxy::InitFfxDx12();
        inputOptions[optiFgIndex].set_disabled(!FfxApiProxy::IsFGReady(), "amd_fidelityfx_dx12.dll is missing");
    }
    else if (!inputOptions[optiFgIndex].disabled && state.activeFgOutput == FGOutput::XeFG && !xefgInitTried &&
             XeFGProxy::Module() == nullptr)
    {
        xefgInitTried = true;
        XeFGProxy::InitXeFG();
        inputOptions[optiFgIndex].set_disabled(XeFGProxy::Module() == nullptr, "libxess_fg.dll is missing");
    }

    // DLSSG inputs requirements
    auto constexpr dlssgInputIndex = (uint32_t) FGInput::DLSSG;
    // inputOptions[dlssgInputIndex].set_disabled(state.streamlineVersion.major == 0, "Game doesn't use streamline");
    inputOptions[dlssgInputIndex].set_disabled(state.swapchainApi == API::DX11, "Unsupported API");

    // FSRFG inputs requirements
    auto constexpr fsrfgInputIndex = (uint32_t) FGInput::FSRFG;
    inputOptions[fsrfgInputIndex].set_disabled(state.swapchainApi != API::DX12, "Unsupported API");

    // FSRFG30 inputs requirements
    auto constexpr fsrfg30InputIndex = (uint32_t) FGInput::FSRFG30;
    inputOptions[fsrfg30InputIndex].set_disabled(state.swapchainApi != API::DX12, "Unsupported API");

    if (!config->FGInput.has_value())
        config->FGInput = config->FGInput.value_or_default(); // need to have a value before combo

    /// FG OUTPUTS

    static std::vector<MenuOption<FGOutput>> outputOptions;
    outputOptions.clear();

    // clang-format off

    outputOptions = {
        { FGOutput::NoFG, "None" },
        { FGOutput::FSRFG, "FSR FG", "FSR3/4-FG, RDNA4 autoupgrades to FSR4-FG\n\nFSR4-FG sometimes better/worse than XeFG" },
        { FGOutput::DLSSG, "DLSSG", "DLSSG output\nCan be used in conjuction with Nukem's for example" },
        { FGOutput::XeFG, "XeFG", "XeFG - heaviest, but best universal FG\n\nXeFG 3 overall deals best with HUD\n\nEnable UI Composition if HUD ghosting" },
        { FGOutput::Reprojection, "Reprojection (WIP)", "Reprojects the game image using new mouse data\nKinda like Reflex 2, perceived latency improvement\n\n- REQUIRES DLSSG VIA STREAMLINE AS INPUT\n- Only works with first person perspective games\n- Only mouse, no controller\n- If possible, disable any mouse/camera smoothing in the game\n" },
    };

    // clang-format on

    // DLSSG output requirements
    auto constexpr dlssgOutputIndex = (uint32_t) FGOutput::DLSSG;
    const bool maySupportDlssg = primaryGpu.vendorId == VendorId::Nvidia;
    const bool hasDlssgReplacement = state.nukemsFgFileAvailable || state.artursFgFileAvailable ||
                                     FfxApiProxy::IsFGReady(false) || !CustomProviders::Scan().dlssg.empty();

    if (!maySupportDlssg && hasDlssgReplacement)
    {
        outputOptions[dlssgOutputIndex].tooltip =
            "No real DLSSG, unsupported hardware\nOnly Nvngx FG replacements available";
    }

    outputOptions[dlssgOutputIndex].set_disabled(!maySupportDlssg && !hasDlssgReplacement,
                                                 "Unsupported hardware and no replacements");

    // For that one case of DX11 DLSSG
    const auto streamlineVersion = state.streamlineVersion;
    const bool nukemsUnsupportedApi =
        state.swapchainApi == API::DX11 &&
        (streamlineVersion == feature_version { 0, 0, 0 } || streamlineVersion > feature_version { 2, 0, 1 });
    inputOptions[nvngxInputIndex].set_disabled(nukemsUnsupportedApi, "Unsupported API");

    // XeFG output requirements
    auto constexpr xefgOutputIndex = (uint32_t) FGOutput::XeFG;
    outputOptions[xefgOutputIndex].set_disabled(state.swapchainApi == API::Vulkan, "Unsupported API");
    // Unsupported FG input selected
    const auto currentInputIndex = (uint32_t) state.activeFgInput;
    if (config->FGInput != FGInput::NoFG && inputOptions.size() > currentInputIndex &&
        inputOptions[currentInputIndex].disabled && state.activeFgInput == config->FGInput)
    {
        LOG_WARN("Resetting FGInput to NoFG: {}", inputOptions[currentInputIndex].label);
        config->FGInput = FGInput::NoFG;

        // Changing active can be dangerous but we are talking about an unsupported mode
        // which shouldn't even actually have taken affect
        state.activeFgInput = FGInput::NoFG;
    }

    // Unsupported FG output selected
    const auto currentOutputIndex = (uint32_t) state.activeFgOutput;
    if (config->FGOutput != FGOutput::NoFG && outputOptions.size() > currentOutputIndex &&
        outputOptions[currentOutputIndex].disabled && state.activeFgOutput == config->FGOutput)
    {
        LOG_WARN("Resetting FGOutput to NoFG: {}", outputOptions[currentOutputIndex].label);
        config->FGOutput = FGOutput::NoFG;
        state.activeFgOutput = FGOutput::NoFG;
    }

    if (!config->FGOutput.has_value())
        config->FGOutput = config->FGOutput.value_or_default(); // need to have a value before combo

    /// FG NVNGX REPLACEMENT

    static std::vector<MenuOption<FGNvngxReplacement>> nvngxOptions;
    nvngxOptions.clear();

    // clang-format off

    nvngxOptions = {
        { FGNvngxReplacement::None, "None (Real DLSSG)", "Real DLSSG, For RTX 40xx and above"},
        { FGNvngxReplacement::Nukems, "Nukem's", "FSR 3 FG" },
        { FGNvngxReplacement::Arturs, "Enabler", "FSR 3 MFG mod" },
        { FGNvngxReplacement::FFX, "FSR 3/4 FG", "FSR 3/4 FG using the FFX upgrade\n\n"
                                                 "Partially based on Nukems, uses SL swapchain\n"
                                                 "Possibly better performance and frame pacing compared to FSR-FG output"},
        { FGNvngxReplacement::Combo, "FFX + Enabler", "Use if FSR4-FG is supported, otherwise stick to Enabler\n\n"
                                                      "FFX used for the middle fake frame, Enabler for the rest\n\n"
                                                      "2x - FFX\n3x - Enabler\n4x - FFX + Enabler\n5x - Enabler\n6x - FFX + Enabler\n\n"
                                                      "Due to pacing, only odd number of fake frames are able to use FFX"},
    };

    // clang-format on

    // Custom ones go after the rest, each one is a value from FGNvngxReplacement::Custom on
    const auto& customFgs = CustomProviders::Scan().dlssg;
    auto constexpr fgNvngxCustomIndex = (uint32_t) FGNvngxReplacement::Custom;

    for (uint32_t i = 0; i < customFgs.size(); i++)
        nvngxOptions.push_back({ (FGNvngxReplacement) (fgNvngxCustomIndex + i), customFgs[i],
                                 StrFmt("Custom DLSSG from custom\\%s\\dlssg", customFgs[i].c_str()) });

    bool replaceFgOutputWithNvngx = false;
    bool showNvngxFgDowndown = false;

    if (config->FGInput == FGInput::NvngxFG)
    {
        config->FGOutput = FGOutput::NoFG;
        replaceFgOutputWithNvngx = true;
    }
    else if (config->FGOutput == FGOutput::DLSSG)
    {
        showNvngxFgDowndown = true;
    }

    auto constexpr fgNvngxNoneIndex = (uint32_t) FGNvngxReplacement::None;
    nvngxOptions[fgNvngxNoneIndex].set_disabled(!maySupportDlssg, "Unsupported hardware");

    if (replaceFgOutputWithNvngx)
    {
        nvngxOptions[fgNvngxNoneIndex].label = "None";
        nvngxOptions[fgNvngxNoneIndex].set_hidden(true);
    }

    auto constexpr fgNvngxNukemsIndex = (uint32_t) FGNvngxReplacement::Nukems;
    nvngxOptions[fgNvngxNukemsIndex].set_disabled(!state.nukemsFgFileAvailable,
                                                  "Missing dlssg_to_fsr3_amd_is_better.dll");

    auto constexpr fgNvngxArtursIndex = (uint32_t) FGNvngxReplacement::Arturs;
    nvngxOptions[fgNvngxArtursIndex].set_disabled(!state.artursFgFileAvailable, "Missing dlss-enabler-headless.dll");

    auto constexpr fgNvngxFfxIndex = (uint32_t) FGNvngxReplacement::FFX;
    if (state.swapchainApi == API::Vulkan)
        nvngxOptions[fgNvngxFfxIndex].set_disabled(!FfxApiProxy::IsFGReadyVk() && !FSR4DriverProviderVk::InitFg(),
                                                   "Missing amd_fidelityfx_framegeneration_vk.dll");
    else
        nvngxOptions[fgNvngxFfxIndex].set_disabled(!FfxApiProxy::IsFGReady(false),
                                                   "Missing amd_fidelityfx_framegeneration_dx12.dll");

    auto constexpr fgNvngxComboIndex = (uint32_t) FGNvngxReplacement::Combo;
    nvngxOptions[fgNvngxComboIndex].set_disabled(state.swapchainApi == API::Vulkan, "Unsupported API");
    nvngxOptions[fgNvngxComboIndex].set_disabled(
        !FfxApiProxy::IsFGReady(false) || !state.artursFgFileAvailable,
        "Missing amd_fidelityfx_framegeneration_dx12.dll\nor missing dlss-enabler-headless.dll");

    // TODO: Automatically switch to any other option

    if (!config->FGNvngxReplacement.has_value())
        config->FGNvngxReplacement = config->FGNvngxReplacement.value_or_default(); // need to have a value before combo

    // Folder names in FGNvngxReplacement aren't case sensitive
    auto isActiveCustomFg = [&config, &state](const std::string& name)
    {
        return config->FGNvngxReplacement.value_or_default() == FGNvngxReplacement::Custom &&
               _stricmp(state.fgNvngxCustom.c_str(), name.c_str()) == 0;
    };

    auto nvngxCombo = [&](const char* label)
    {
        auto current = config->FGNvngxReplacement.value_or_default();

        if (current == FGNvngxReplacement::Custom)
            current = (FGNvngxReplacement) (fgNvngxCustomIndex +
                                            (std::ranges::find_if(customFgs, isActiveCustomFg) - customFgs.begin()));

        auto selected = current;
        PopulateCombo(label, selected, nvngxOptions);

        if (selected == current)
            return;

        if ((uint32_t) selected >= fgNvngxCustomIndex)
        {
            state.fgNvngxCustom = customFgs[(uint32_t) selected - fgNvngxCustomIndex];
            config->FGNvngxReplacement = FGNvngxReplacement::Custom;
        }
        else
        {
            state.fgNvngxCustom.clear();
            config->FGNvngxReplacement = selected;
        }
    };

    if (state.activeFgInput != FGInput::ForceXeLL)
    {
        SectionTitle("Frame Generation");
        ShowTooltip("Which copium do you choose?");

        if (ImGui::BeginTable("fgSelection", 1, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();

            PopulateCombo("FG Input", config->FGInput, inputOptions);
            ShowTooltip("The data source to be used for FG\n"
                        "The native FG which the game supports");

            ImGui::TableNextColumn();

            if (replaceFgOutputWithNvngx)
            {
                // Disable None?
                nvngxCombo("FG Nvngx");
                ShowTooltip("What backend to use instead of the real DLSSG");
            }
            else
            {
                PopulateCombo("FG Output", config->FGOutput, outputOptions);
                ShowTooltip("The FG that you will actually be using");
            }

            if (showNvngxFgDowndown)
            {
                ImGui::TableNextColumn();

                nvngxCombo("FG Nvngx Replacement");
                ShowTooltip("What backend to use instead of the real DLSSG");
            }

            ImGui::EndTable();
        }

        // Try to avoid having None selected when the gpu doesn't support DLSSG + some fallbacks
        if (!maySupportDlssg && (replaceFgOutputWithNvngx || showNvngxFgDowndown) &&
            config->FGNvngxReplacement.value_or_default() == FGNvngxReplacement::None)
        {
            if (state.nukemsFgFileAvailable)
                config->FGNvngxReplacement.set_volatile_value(FGNvngxReplacement::Nukems);

            else if (state.artursFgFileAvailable)
                config->FGNvngxReplacement.set_volatile_value(FGNvngxReplacement::Arturs);

            else if (FfxApiProxy::IsFGReady(false))
                config->FGNvngxReplacement.set_volatile_value(FGNvngxReplacement::FFX);

            else if (!customFgs.empty())
            {
                state.fgNvngxCustom = customFgs[0];
                config->FGNvngxReplacement.set_volatile_value(FGNvngxReplacement::Custom);
            }
        }

        const bool nvngxFgChanged =
            (replaceFgOutputWithNvngx || showNvngxFgDowndown) &&
            (state.activeFgNvngx != config->FGNvngxReplacement.value_or_default() ||
             (state.activeFgNvngx == FGNvngxReplacement::Custom && !isActiveCustomFg(state.activeFgNvngxCustom)));
        // XeFG input to XeFG output runs without OptiScaler's FG output
        auto configFgOutput = config->FGOutput.value_or_default();

        if (config->FGInput.value_or_default() == FGInput::XeFG && configFgOutput == FGOutput::XeFG)
            configFgOutput = FGOutput::NoFG;

        state.fgSettingsChanged = state.activeFgOutput != configFgOutput ||
                                  state.activeFgInput != config->FGInput.value_or_default() || nvngxFgChanged;

        if (state.fgSettingsChanged)
        {
            ImGui::Spacing();
            ImGui::TextColored(StatusError(), "Save Settings and restart to apply the changes");
            ImGui::Spacing();
        }

        // XeFG input to XeFG output: the game's own XeFG, like Override DLSSG Ratio
        if (XeFGInputs::Passthrough() && XeFGInputs::MaxInterpolations() >= 1)
        {
            ImGui::PushItemWidth(150.0f * menuResScale);
            RenderRatioOverrideSlider("Override XeFG Ratio", config->FGXeFGOverrideInterpolationCount,
                                      (int) XeFGInputs::MaxInterpolations());
            ImGui::PopItemWidth();
        }

        const bool dlssgInputOrOutput =
            state.activeFgOutput == FGOutput::DLSSG || state.activeFgInput == FGInput::DLSSG;

        ImGui::BeginDisabled(state.dlssgGameDMFGSupported && config->FGDLSSGOverrideForceDMFG.value_or_default());
        if (state.dlssgMfgMax.has_value() && state.dlssgMfgMax.value() >= 1 && !dlssgInputOrOutput)
        {
            ImGui::PushItemWidth(150.0f * menuResScale);

            if (RenderRatioOverrideSlider("Override DLSSG Ratio", config->FGDLSSGOverrideInterpolationCount,
                                          state.dlssgMfgMax.value()))
            {
                LOG_DEBUG("DLSSG Interpolation Count set to: {}",
                          config->FGDLSSGOverrideInterpolationCount.has_value()
                              ? std::to_string(config->FGDLSSGOverrideInterpolationCount.value())
                              : std::string("Default"));

                StreamlineHooks::updateDlssgOptions();
            }

            ImGui::PopItemWidth();
        }

        ImGui::EndDisabled();

        if (state.dlssgGameDMFGSupported && !dlssgInputOrOutput)
        {
            ImGui::SameLine(0.0f, 16.0f);

            if (bool dynamicMFG = config->FGDLSSGOverrideForceDMFG.value_or_default();
                ImGui::Checkbox("Force Dynamic MFG", &dynamicMFG))
            {
                config->FGDLSSGOverrideForceDMFG = dynamicMFG;
                StreamlineHooks::updateDlssgOptions();
            }

            ImGui::BeginDisabled(state.dlssgLastSetMode != sl::DLSSGMode::eDynamic);
            static float fpsTarget = config->FGDLSSGFramerateTargetDMFG.value_or_default();

            // Re-sync with the config when the slider isn't in use
            if (!ImGui::IsItemActive() && config->FGDLSSGFramerateTargetDMFG.value_or_default() != fpsTarget)
                fpsTarget = config->FGDLSSGFramerateTargetDMFG.value_or_default();

            const float fpsSliderMax = (float) std::max(200, refreshRate);
            ImGui::SliderFloat("DMFG FPS Target", &fpsTarget, 0, fpsSliderMax, "%.0f");

            ShowTooltip("An active limit of 0 means auto-detect the display refresh rate");

            if (ImGui::Button("Apply Target"))
            {
                config->FGDLSSGFramerateTargetDMFG = fpsTarget;
                StreamlineHooks::updateDlssgOptions();
            }

            ImGui::SameLine(0.0f, 16.0f);

            if (ImGui::Button("Reset Target"))
            {
                fpsTarget = 0.0f;
                config->FGDLSSGFramerateTargetDMFG.reset();
            }

            ImGui::EndDisabled();
        }

        auto fgOutput = state.CurrentFG();
        if ((state.activeFgOutput != FGOutput::Reprojection && state.activeFgOutput != FGOutput::NoFG &&
             state.activeFgInput != FGInput::NoFG && state.activeFgInput != FGInput::NvngxFG) &&
            fgOutput)
        {
            ImGui::Checkbox("Show Detected UI", &state.fgHudlessCompare);
            ShowTooltip("Needs HUDless texture to compare with final image.\n"
                        "UI elements and ONLY UI elements should have a pink tint!");

            const auto isUsingUIAny = fgOutput->IsUsingUIAny();

            ImGui::BeginDisabled(!isUsingUIAny);

            if (bool drawUIOverFG = config->FGDrawUIOverFG.value_or_default();
                ImGui::Checkbox("Draw UI over", &drawUIOverFG))
            {
                config->FGDrawUIOverFG = drawUIOverFG;
            }
            GnuUi::HelpWithLiveAdvice(
                "Draws captured UI texture over the generated frame (recommended: Off unless HUD is missing or flickers).",
                [&]() -> std::string
                {
                    const bool hasUi = fgOutput->IsUsingUIAny();
                    const bool hasHudless = fgOutput->IsUsingHudlessAny();
                    if (!hasUi)
                        return "Live output: No UI resource captured yet (button inactive until UI texture is seen).";
                    if (config->FGDrawUIOverFG.value_or_default())
                        return hasHudless
                                   ? "Live output: On with UI + HUDless detected. Disable if HUD looks doubled or overly bright."
                                   : "Live output: On with UI captured, but no HUDless buffer yet — keep Off if game handles UI natively.";
                    return hasHudless
                               ? "Live output: Recommended (Off) with HUDless + UI active. Enable only if HUD elements disappear during FG."
                               : "Live output: Off. Enable only if in-game UI fails to appear over generated frames.";
                });

            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 16.0f);

            ImGui::BeginDisabled(!isUsingUIAny || !config->FGDrawUIOverFG.value_or_default());

            if (bool uiPremultipliedAlpha = config->FGUIPremultipliedAlpha.value_or_default();
                ImGui::Checkbox("UI Premult. alpha", &uiPremultipliedAlpha))
            {
                config->FGUIPremultipliedAlpha = uiPremultipliedAlpha;
            }
            ShowTooltip("If UI is too bright, disable this option");

            ImGui::EndDisabled();
        }

        const bool showOutputSpecificFGSettings =
            state.activeFgInput == FGInput::DLSSG || state.activeFgInput == FGInput::FSRFG ||
            state.activeFgInput == FGInput::FSRFG30 || state.activeFgInput == FGInput::XeFG;

        const bool showHudCutoff = state.activeFgInput == FGInput::NvngxFG || state.activeFgOutput == FGOutput::FSRFG;

        if (showOutputSpecificFGSettings || showHudCutoff)
        {
            if (auto ch = ScopedCollapsingHeader("Advanced FG Settings"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};
                ImGui::Spacing();

                if (showOutputSpecificFGSettings)
                {
                    auto fgOutput = state.CurrentFG();
                    if (fgOutput)
                    {
                        ImGui::BeginDisabled(!fgOutput->IsActive());

                        const auto isUsingUIAny = fgOutput->IsUsingUIAny();
                        const auto isUsingHudlessAny = fgOutput->IsUsingHudlessAny();

                        bool disableUI = config->FGDisableUI.value_or_default();
                        ImGui::BeginDisabled(!isUsingUIAny && !disableUI);

                        if (ImGui::Checkbox("Disable UI texture", &disableUI))
                        {
                            config->FGDisableUI = disableUI;
                            fgOutput->UpdateTarget();
                        }

                        ShowTooltip("For when the game sends a UI texture, but you want to disable it");

                        ImGui::EndDisabled();

                        ImGui::SameLine(0.0f, 16.0f);

                        bool disableHudless = config->FGDisableHudless.value_or_default();
                        ImGui::BeginDisabled(!isUsingHudlessAny && !disableHudless);

                        if (ImGui::Checkbox("Disable HUDless", &disableHudless))
                        {
                            config->FGDisableHudless = disableHudless;
                        }

                        ShowTooltip("For when the game sends HUDless, but you want to disable it");

                        ImGui::EndDisabled();

                        bool depthValidNow = config->FGDepthValidNow.value_or_default();
                        if (ImGui::Checkbox("Depth as ValidNow", &depthValidNow))
                            config->FGDepthValidNow = depthValidNow;

                        ShowTooltip("Will use more VRAM, but Uniscaler needs this\n"
                                    "Maybe some other games might need too");

                        ImGui::SameLine(0.0f, 16.0f);

                        bool velocityValidNow = config->FGVelocityValidNow.value_or_default();
                        if (ImGui::Checkbox("Velocity as ValidNow", &velocityValidNow))
                            config->FGVelocityValidNow = velocityValidNow;

                        ShowTooltip("Will use more VRAM, but Uniscaler needs this\n"
                                    "Maybe some other games might need too");

                        bool hudlessValidNow = config->FGHudlessValidNow.value_or_default();
                        if (ImGui::Checkbox("HUDless as ValidNow", &hudlessValidNow))
                            config->FGHudlessValidNow = hudlessValidNow;

                        ShowTooltip("Will use more VRAM, but some games might need this");

                        ImGui::SameLine(0.0f, 16.0f);

                        bool firstHudless = config->FGOnlyAcceptFirstHudless.value_or_default();
                        if (ImGui::Checkbox("Accept First HUDless", &firstHudless))
                            config->FGOnlyAcceptFirstHudless = firstHudless;

                        ShowTooltip("If source tags more than one HUDless, only use the first one");

                        if (bool skipReset = config->FGSkipReset.value_or_default();
                            ImGui::Checkbox("Skip Reset", &skipReset))
                        {
                            config->FGSkipReset = skipReset;
                        }

                        ShowTooltip("Don't use reset signals from FG Inputs");

                        ImGui::EndDisabled();

                        ImGui::PushItemWidth(80.0f * menuResScale);

                        auto frameAhead = config->FGAllowedFrameAhead.value_or_default();
                        if (ImGui::InputInt("Frame Ahead", &frameAhead, 1, 1) && frameAhead > 0 && frameAhead < 4)
                        {
                            config->FGAllowedFrameAhead = frameAhead;
                        }

                        ShowTooltip("Number of frames the FG is allowed to be ahead of the game\n"
                                    "Might prevent FG on/off switching, but also might cause issues");

                        ImGui::PopItemWidth();

                        ImGui::SameLine(0.0f, 16.0f);

                        const char* ftSources[] = { "Input", "Opti", "Zero" };
                        const char* ftSourceInfos[] = { "Uses frametimes provided by\nDLSSG or FSR-FG ",
                                                        "Uses frametimes calculated by Opti",
                                                        "Let XeFG to handle frametimes" };

                        auto currentSet = (int) config->FTInput.value_or_default();
                        auto currentSourceCount = state.activeFgOutput == FGOutput::XeFG ? 3 : 2;

                        ImGui::PushItemWidth(95.0f * menuResScale);

                        if (ImGui::BeginCombo("FT Input", ftSources[currentSet]))
                        {
                            for (size_t i = 0; i < currentSourceCount; i++)
                            {

                                if (ImGui::Selectable(ftSources[i], currentSet == i))
                                {
                                    LOG_DEBUG("FTInput has changed {} -> {}", ftSources[currentSet], ftSources[i]);
                                    config->FTInput = (FrameTimeSource) i;
                                }

                                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                                    ImGui::SetTooltip(ftSourceInfos[i]);
                            }

                            ImGui::EndCombo();
                        }

                        ImGui::PopItemWidth();

                        ShowTooltip("Select source for frametime\n"
                                    "Might help frame pacing and stutter issues");
                    }
                }

                if (showHudCutoff)
                {
                    float fgHudCutoff = config->FGHudCutoff.value_or_default();
                    if (ImGui::SliderFloat("Hud Cutoff", &fgHudCutoff, 0.00f, 1.0f, "%.2f"))
                        config->FGHudCutoff = fgHudCutoff;

                    ShowTooltip("Cutoffs transparency from UI to help with interpolation\n"
                                "You can use Show Detected UI to see the difference\n0.0 is auto");
                }
            }
        }
    }
}

// Replaces the Active checkbox + MFG combo of FG outputs with a single slider
// maxInterpolationCount of 0 means the output doesn't generate frames, "On" is shown instead of "2X"
void MenuCommon::RenderFGModeSlider(RenderMenuContext& ctx, const char* label, int maxInterpolationCount,
                                    CustomOptional<int>* countConfig, const char* tooltip)
{
    auto& state = ctx.state;
    auto config = ctx.config;

    // -1 = Default (follow game), 0 = Off, >0 = interpolated frame count
    auto modeName = [&](int mode) -> std::string
    {
        if (mode < 0)
            return "Default";

        if (mode == 0)
            return "Off";

        if (maxInterpolationCount == 0)
            return "On";

        return std::format("{}X", mode + 1);
    };

    const int maxMode = std::max(maxInterpolationCount, 1);

    int current = 0;
    if (config->FGFollowsGame())
        current = -1;
    else if (config->FGEnabled.value_or_default())
        current = countConfig != nullptr ? std::clamp(countConfig->value_or_default(), 1, maxMode) : 1;

    // Slider order: Off, (Default), 2X, 3X... up to the output's max
    std::vector<int> modes { 0 };
    if (Config::FGCanFollowGame())
        modes.push_back(-1);

    for (int mode = 1; mode <= maxMode; mode++)
        modes.push_back(mode);

    int index = (int) (std::find(modes.begin(), modes.end(), current) - modes.begin());
    if (index >= (int) modes.size())
        index = 0;

    auto stepName = [&](int step) -> std::string
    {
        const int mode = modes[step];
        if (mode >= 0)
            return modeName(mode);

        const int gameMode =
            state.dlssgInputGameEnabled ? std::min(state.dlssgInputGameInterpolationCount, maxMode) : 0;
        return std::format("{} ({})", modeName(mode), modeName(gameMode));
    };

    ImGui::PushItemWidth(150.0f * ctx.menuResScale);

    if (RenderStepSlider(label, index, (int) modes.size(), stepName) && modes[index] != current)
    {
        const int mode = modes[index];
        fgHotkeyLeftDefault = false;

        if (mode < 0)
        {
            config->FGEnabled = std::optional<bool> {};
        }
        else
        {
            config->FGEnabled = mode > 0;

            if (mode > 0 && countConfig != nullptr)
                *countConfig = mode;
        }

        LOG_DEBUG("FG mode set to: {}", modeName(mode));

        if (config->IsFGEnabled())
            state.fgChanged = true;
        else
            state.xefgDynamicCapFps = 0.0f;
    }

    ImGui::PopItemWidth();

    if (tooltip != nullptr)
        ShowTooltip(tooltip);
    else if (Config::FGCanFollowGame())
        ShowTooltip("Frame Generation mode\nDefault follows the game's DLSS FG setting");
    else
        ShowTooltip("Frame Generation mode");
}

void MenuCommon::RenderFrameGenerationRuntimeSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;
    auto& primaryGpu = *ctx.primaryGpu;
    auto fgOutput = state.CurrentFG();

    const UiTargetMode uiTargetMode = getUiTargetMode();
    const bool outputIsHdr = uiTargetMode != UiTargetMode::SDR;

    // FSR FG controls
    if (ScopedCard::Shows("fg_fsrfg") && state.activeFgOutput == FGOutput::FSRFG &&
        state.activeFgInput != FGInput::NoFG && state.FGSwapchainExists())
    {
        if (state.activeFgInput != FGInput::Upscaler || (currentFeature != nullptr && !currentFeature->IsFrozen()) &&
                                                            (state.currentVkFG != nullptr || FfxApiProxy::IsFGReady()))
        {
            ScopedCard card { "FSR FG Settings" };

            // The output resets an index from a game with more FFX versions
            if (_ffxFGIndex < 0 || _ffxFGIndex >= (int) state.ffxFGVersionNames.size())
                _ffxFGIndex = config->FfxFGIndex.value_or_default();

            if (state.ffxFGVersionNames.size() > 0)
            {
                ImGui::PushItemWidth(115.0f * menuResScale);

                auto currentName = StrFmt("FSR %s", state.ffxFGVersionNames[_ffxFGIndex]);
                if (ImGui::BeginCombo("FFX FG Version", currentName.c_str()))
                {
                    for (int n = 0; n < state.ffxFGVersionIds.size(); n++)
                    {
                        auto name = StrFmt("FSR %s", state.ffxFGVersionNames[n]);
                        if (ImGui::Selectable(name.c_str(), config->FfxFGIndex.value_or_default() == n))
                        {
                            _ffxFGIndex = n;
                            config->FfxFGIndex = _ffxFGIndex;
                            state.fgChanged = true;
                            state.scChanged = true;
                        }
                    }

                    ImGui::EndCombo();
                }
                ImGui::PopItemWidth();

                ShowTooltip("List of FGs reported by FFX SDK");
            }

            RenderFGModeSlider(ctx, "Frame Gen##fsrfg", 1, nullptr);
            RenderSharedDynamicFGControls(menuResScale, "##fsrfgDyn", fgOutput);

            bool fgAsync = config->FGAsync.value_or_default();
            if (ImGui::Checkbox("Allow Async", &fgAsync))
            {
                config->FGAsync = fgAsync;

                if (config->IsFGEnabled())
                {
                    state.fgChanged = true;
                    state.scChanged = true;
                    LOG_DEBUG("Async set FGChanged");
                }
            }
            ShowTooltip("Enable Async for better FG performance\nMight cause crashes, especially with HUD Fix!");

            if (state.amdFlipMeterCreated)
            {
                ImGui::SameLine(0.0f, 16.0f);

                bool disableFlipMetering = config->FSRFGDisableFlipMetering.value_or_default();
                if (ImGui::Checkbox("Disable HW Flip Metering", &disableFlipMetering))
                {
                    config->FSRFGDisableFlipMetering = disableFlipMetering;
                    Amdxc64Hooks::ApplyFlipMeterOverride();
                }
                ShowTooltip("Overrides the AMD hardware flip metering requested by FSR");

                ImGui::SameLine(0.0f, 16.0f);

                if (state.amdFlipMeterMode != 0)
                    ImGui::TextDisabled("(Mode %u)", state.amdFlipMeterMode);
                else
                    ImGui::TextDisabled("(Off)");

                ShowTooltip("Flip metering mode applied in the driver\nFSR only requests it in exclusive or "
                            "borderless fullscreen");
            }

            ImGui::Spacing();

            if (auto ch = ScopedCollapsingHeader("Advanced FSR FG Settings"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};
                ImGui::Spacing();

                if (ImGui::BeginTable("fsrfgAdvanced", 2, ImGuiTableFlags_SizingStretchSame))
                {
                    ImGui::TableNextColumn();
                    if (ConfigCheckbox("Debug View##2", config->FGDebugView,
                                       "Enable FSR3.1-FG Debug view\n\n"
                                       "Top left: Game Motion Vectors\n"
                                       "Top middle: GMV Depth\n"
                                       "Top right: Optical Flow MV\n"
                                       "Middle: Interpolated frame only\n"
                                       "Bottom left: Disocclusion mask\n"
                                       "Bottom middle: Interpolation source (w/o UI)\n"
                                       "Bottom right: HUDless resource") &&
                        config->IsFGEnabled())
                    {
                        state.fgChanged = true;
                        LOG_DEBUG("DebugView set FGChanged");
                    }

                    if (state.currentFG && state.currentFG->Version().major > 3)
                    {
                        ImGui::TableNextColumn();
                        if (ConfigCheckbox("Enable Watermark", config->FSRFGEnableWatermark,
                                           "Enables the FSR FG watermark"))
                        {
                            Util::SetFlagEnvVar(L"MLFI-WATERMARK", config->FSRFGEnableWatermark.value_or_default());

                            // The driver reads the variable on context creation, SCchanged also required
                            if (config->IsFGEnabled())
                            {
                                state.fgChanged = true;
                                state.scChanged = true;
                            }
                        }
                    }

                    ImGui::TableNextColumn();
                    ImGui::Checkbox("FG Only Generated", &state.fgOnlyGenerated);
                    ShowTooltip("Display only FSR 3.1 Generated frames");

                    ImGui::TableNextColumn();
                    ConfigCheckbox("Debug Reset Lines", config->FGDebugResetLines,
                                   "Enables drawing of Interpolation skip lines");

                    ImGui::TableNextColumn();
                    ConfigCheckbox("Debug Tear Lines", config->FGDebugTearLines,
                                   "Enables drawing of Tear and Interpolation skip lines");

                    ImGui::TableNextColumn();
                    ConfigCheckbox("Debug Pacing Lines", config->FGDebugPacingLines, "Enables drawing of Pacing lines");

                    ImGui::EndTable();
                }

                ImGui::Spacing();
                if (ImGui::TreeNode("FG Rectangle Settings"))
                {
                    ImGui::PushItemWidth(95.0f * menuResScale);
                    int rectLeft = config->FGRectLeft.value_or(0);
                    if (ImGui::InputInt("Rect Left", &rectLeft))
                        config->FGRectLeft = rectLeft;

                    ImGui::SameLine(0.0f, 16.0f);
                    int rectTop = config->FGRectTop.value_or(0);
                    if (ImGui::InputInt("Rect Top", &rectTop))
                        config->FGRectTop = rectTop;

                    int rectWidth = config->FGRectWidth.value_or(0);
                    if (ImGui::InputInt("Rect Width", &rectWidth))
                        config->FGRectWidth = rectWidth;

                    ImGui::SameLine(0.0f, 16.0f);
                    int rectHeight = config->FGRectHeight.value_or(0);
                    if (ImGui::InputInt("Rect Height", &rectHeight))
                        config->FGRectHeight = rectHeight;

                    ImGui::PopItemWidth();
                    ShowTooltip("Frame generation rectangle, adjust for letterboxed content");

                    ImGui::BeginDisabled(!config->FGRectLeft.has_value() && !config->FGRectTop.has_value() &&
                                         !config->FGRectWidth.has_value() && !config->FGRectHeight.has_value());

                    if (ImGui::Button("Reset FG Rect"))
                    {
                        config->FGRectLeft.reset();
                        config->FGRectTop.reset();
                        config->FGRectWidth.reset();
                        config->FGRectHeight.reset();
                    }

                    ShowTooltip("Resets Frame generation rectangle");

                    ImGui::EndDisabled();
                    ImGui::TreePop();
                }

                // Vulkan FSR-FG reports FFX SDK versions, SDK 1.1.3 is FSR 3.1.3
                auto fg = state.CurrentFG();
                auto fptMinVersion =
                    state.currentVkFG != nullptr ? feature_version { 1, 1, 3 } : feature_version { 3, 1, 3 };
                if (fg != nullptr && strcmp(fg->Name(), "FSR-FG") == 0 && fg->Version() >= fptMinVersion)
                {
                    ImGui::Spacing();

                    if (ImGui::TreeNode("Frame Pacing Tuning"))
                    {
                        auto fptEnabled = config->FGFramePacingTuning.value_or_default();
                        if (ImGui::Checkbox("Enable Tuning", &fptEnabled))
                        {
                            config->FGFramePacingTuning = fptEnabled;
                            state.fsrfgFramePaceTuningChanged = true;
                        }

                        ImGui::BeginDisabled(!config->FGFramePacingTuning.value_or_default());

                        ImGui::PushItemWidth(115.0f * menuResScale);
                        auto fptSafetyMargin = config->FGFPTSafetyMarginInMs.value_or_default();
                        if (ImGui::InputFloat("Safety Margins in ms", &fptSafetyMargin, 0.01f, 0.1f, "%.2f"))
                            config->FGFPTSafetyMarginInMs = fptSafetyMargin;
                        ShowTooltip("Safety margins in millisecons\n"
                                    "FSR default value: 0.1ms\n"
                                    "Opti default value: 0.01ms");

                        auto fptVarianceFactor = config->FGFPTVarianceFactor.value_or_default();
                        if (ImGui::SliderFloat("Variance Factor", &fptVarianceFactor, 0.0f, 1.0f, "%.2f"))
                            config->FGFPTVarianceFactor = fptVarianceFactor;
                        ShowTooltip("Variance factor\n"
                                    "FSR default value: 0.1\n"
                                    "Opti default value: 0.3");
                        ImGui::PopItemWidth();

                        // FFX's Vulkan swapchain only reads the safety margin and variance factor
                        ImGui::BeginDisabled(state.currentVkFG != nullptr);

                        auto fpHybridSpin = config->FGFPTAllowHybridSpin.value_or_default();
                        if (ImGui::Checkbox("Enable Hybrid Spin", &fpHybridSpin))
                            config->FGFPTAllowHybridSpin = fpHybridSpin;
                        ShowTooltip("Allows pacing spinlock to sleep, should reduce CPU usage\n"
                                    "Might cause slow ramp up of FPS");

                        ImGui::PushItemWidth(115.0f * menuResScale);
                        auto fptHybridSpinTime = config->FGFPTHybridSpinTime.value_or_default();
                        if (ImGui::SliderInt("Hybrid Spin Time", &fptHybridSpinTime, 0, 100))
                            config->FGFPTHybridSpinTime = fptHybridSpinTime;
                        ShowTooltip("How long to spin if FPTHybridSpin is true. Measured in timer "
                                    "resolution units.\n"
                                    "Not recommended to go below 2. Will result in frequent overshoots");
                        ImGui::PopItemWidth();

                        auto fpWaitForSingleObjectOnFence =
                            config->FGFPTAllowWaitForSingleObjectOnFence.value_or_default();
                        if (ImGui::Checkbox("Enable WaitForSingleObjectOnFence", &fpWaitForSingleObjectOnFence))
                        {
                            config->FGFPTAllowWaitForSingleObjectOnFence = fpWaitForSingleObjectOnFence;
                        }
                        ShowTooltip("Allows WaitForSingleObject instead of spinning for fence value");

                        ImGui::EndDisabled();

                        if (ImGui::Button("Apply Timing Changes"))
                            state.fsrfgFramePaceTuningChanged = true;

                        ImGui::EndDisabled();
                        ImGui::TreePop();
                    }
                }

                ImGui::Spacing();
                ImGui::Spacing();
            }
        }
    }

    // XeFG controls
    if (ScopedCard::Shows("fg_xefg") && state.activeFgOutput == FGOutput::XeFG &&
        state.activeFgInput != FGInput::NoFG && state.activeFgInput != FGInput::ForceXeLL &&
        state.currentFGSwapchain != nullptr && XeFGProxy::InitXeFG() && fgOutput)
    {
        ScopedCard card { "XeFG Settings" };

        bool ignoreChecks = config->FGXeFGIgnoreInitChecks.value_or_default();

        bool nativeAA = false;
        if (state.activeFgInput == FGInput::Upscaler && currentFeature != nullptr)
            nativeAA = currentFeature->RenderWidth() == currentFeature->DisplayWidth();

        bool allowDilatedMV = config->FGXeFGAllowDilatedMV.value_or_default();
        const bool correctMVs = fgOutput->IsLowResMV() || nativeAA ||
                                (State::Instance().gameQuirks & GameQuirk::ForceFGRenderSizeMVs) ||
                                ignoreChecks || allowDilatedMV;

        if (!correctMVs || (!ignoreChecks && state.realExclusiveFullscreen))
        {
            config->FGEnabled.set_volatile_value(false);
            config->FGXeFGDebugView.reset();
        }

        const bool expectedDepthInverted =
            config->FGXeFGDepthInverted.value_or(State::Instance().gameEngine == GameEngineType::Unreal);
        const bool restartNeeded = expectedDepthInverted != fgOutput->IsInvertedDepth() ||
                                   config->FGXeFGJitteredMV.value_or_default() != fgOutput->IsJitteredMVs() ||
                                   config->FGXeFGHighResMV.value_or_default() == fgOutput->IsLowResMV();

        bool cantActivate = false;
        if (restartNeeded)
        {
            ImGui::TextColored(StatusWarn(), "Restart the game to apply correct XeFG settings!");
        }
        else
        {
            if (!correctMVs)
                ImGui::TextColored(StatusError(), "Requires disabling dilated motion vectors (or check 'Allow Dilated Motion Vectors')");

            if (!ignoreChecks && state.realExclusiveFullscreen)
            {
                cantActivate = true;
                ImGui::TextColored(StatusError(), "Borderless display mode required!");
            }

            if (!ignoreChecks && outputIsHdr)
            {
                if (state.currentSwapchainDesc.BufferDesc.Format >= DXGI_FORMAT_R32G32B32A32_TYPELESS &&
                    state.currentSwapchainDesc.BufferDesc.Format <= DXGI_FORMAT_R16G16B16A16_SINT)
                {
                    cantActivate = true;
                    ImGui::TextColored(StatusError(), "XeFG only supports HDR10");
                }
            }
        }

        if (!correctMVs || cantActivate || ignoreChecks)
        {
            if (ImGui::Checkbox("Ignore Init Checks", &ignoreChecks))
                config->FGXeFGIgnoreInitChecks = ignoreChecks;

            ShowTooltip("Ignores all prechecks for XeFG\n"
                        "Don't use this option to skip MV size warning for UE games!\n"
                        "It might cause crashes and bad IQ!");
        }

        const int ceiling = std::clamp(config->FGXeFGMaxInterpolatedFrames.value_or(5), 1, 9);
        const int unlockedMax = fgOutput->GetMaxInterpolationCount();
        const int maxCount = std::max({ unlockedMax, ceiling, 1 });
        if (config->FGXeFGInterpolationCount.value_or_default() > maxCount)
            config->FGXeFGInterpolationCount.set_volatile_value(maxCount);

        const bool dynamicMFG = maxCount >= 1 && config->FGXeFGDynamicMFG.value_or_default();

        // Frame Gen at 2X: Dynamic MFG only switches between off and 2X
        const bool dynamicOnOff =
            std::clamp(config->FGXeFGInterpolationCount.value_or_default(), 1, std::max(maxCount, 1)) == 1;

        ImGui::Text("Current XeFG state:");
        ImGui::SameLine();
        if (!fgOutput->IsActive())
        {
            ImGui::TextColored(StatusError(), "OFF");
        }
        else
        {
            // Dynamic MFG's 1X keeps FG running with no generated frames
            const auto count = fgOutput->GetInterpolatedFrameCount();
            const auto color = count > 0 ? ImVec4(0.f, 1.f, 0.25f, 1.f) : ImVec4(1.0f, 0.647f, 0.0f, 1.f);
            ImGui::TextColored(toneMapColor(color), std::format("ON {}x", count + 1).c_str());

            if (dynamicMFG)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("(Dynamic)");
            }
        }

        ImGui::BeginDisabled(!correctMVs || cantActivate);

        // Dynamic MFG: the Frame Gen setting is the most, the multiplier follows the game's frame rate
        if (dynamicMFG)
            RenderFGModeSlider(ctx, "Max Frame Gen###xefgMode", maxCount, &config->FGXeFGInterpolationCount,
                               "The highest multiplier Dynamic MFG may use");
        else
            RenderFGModeSlider(ctx, "Frame Gen###xefgMode", maxCount, &config->FGXeFGInterpolationCount);

        if (maxCount >= 1)
        {
            ImGui::SameLine(0.0f, 16.0f);

            if (bool dynamic = dynamicMFG; ImGui::Checkbox("Dynamic MFG##xefg", &dynamic))
            {
                config->FGXeFGDynamicMFG = dynamic;
                if (!dynamic)
                {
                    state.xefgDynamicCapFps = 0.0f;
                    state.fgChanged = true;
                }
            }

            ShowTooltip("Changes the multiplier on the fly to hit the target FPS,\n"
                        "up to the Frame Gen setting (at 2X: FG on or off).");
        }

        bool paceOnSwapchain = config->FGXeFGPaceOnSwapchain.value_or(true);
        if (GnuUi::Checkbox("Pace on Swapchain", &paceOnSwapchain))
            config->FGXeFGPaceOnSwapchain = paceOnSwapchain;
        GnuUi::HelpWithLiveAdvice(
            "Relocated after Dispatch to reduce CPU stalls while keeping DXGI swapchain latency bounded.",
            [&]() -> std::string
            {
                const auto fs = FrameStats::Compute();
                if (!paceOnSwapchain)
                    return "Live output: Off (Recommended On). Enable to prevent swapchain frame-queue buildup during FG bursts.";
                return fs.samples >= 30
                           ? std::format("Live output: Recommended (On). Present avg {:.1f} FPS / 1% low {:.1f} FPS (last FG present {:.2f} ms).",
                                         fs.avgFps, fs.low1Fps, state.lastFGPresentMs)
                           : "Live output: Recommended (On). Tune the wait slider right of this box if micro-stutter occurs.";
            },
            "XeFG.PaceOnSwapchain");

        if (paceOnSwapchain)
        {
            ImGui::SameLine(0.0f, 12.0f);
            int waitMs = std::clamp(config->FGXeFGMaxWaitMs.value_or_default(), 0, 100);
            ImGui::SetNextItemWidth(100.0f * menuResScale);
            if (ImGui::SliderInt("##xefgWaitMs", &waitMs, 0, 20, "%d ms wait", ImGuiSliderFlags_AlwaysClamp))
                config->FGXeFGMaxWaitMs = waitMs;
            GnuUi::HelpWithLiveAdvice(
                "Max wait timeout for the DXGI frame latency waitable object after Dispatch (recommended: 2 ms).",
                [&]() -> std::string
                {
                    const auto fs = FrameStats::Compute();
                    if (waitMs == 0)
                        return "Live output: 0 ms (polling). Raise to 1-3 ms if queue latency feels floaty or frames pile up.";
                    if (fs.samples >= 30 && fs.low1Fps < fs.avgFps * 0.65f)
                        return std::format("Live output: 1% low ({:.1f}) trails avg ({:.1f} FPS). Try lowering wait by 1 ms or check base GPU load.",
                                             fs.low1Fps, fs.avgFps);
                    return std::format("Live output: {} ms bounded wait active (present {:.2f} ms). Raise slightly to clamp latency; lower toward 1 ms if throughput drops.",
                                       waitMs, state.lastFGPresentMs);
                },
                "XeFG.MaxWaitMs");
            if (ImGui::IsItemDeactivatedAfterEdit())
                config->SaveIni();
        }

        ImGui::SameLine(0.0f, 16.0f);
        if (GnuUi::Checkbox("Allow Dilated Motion Vectors", &allowDilatedMV))
            config->FGXeFGAllowDilatedMV = allowDilatedMV;
        GnuUi::HelpWithLiveAdvice(
            "Lets XeFG run when a game only supplies full-resolution dilated motion vectors, e.g. Unreal Engine (recommended: Off unless blocked).",
            [&]() -> std::string
            {
                if (fgOutput->IsLowResMV() || nativeAA)
                    return "Live output: Render-resolution MVs active — keeping this Off is ideal for cleanest interpolation.";
                if (!allowDilatedMV)
                    return "Live output: Dilated MVs detected! XeFG is blocked unless you enable this option or disable dilated MVs in engine.";
                return "Live output: On (Allowing dilated MVs). If ghosting around fast thin edges appears, check game MV settings.";
            });

        if (dynamicMFG)
        {
            float xefgFpsTarget = config->FGXeFGFramerateTargetDMFG.value_or(144.0f);
            const float fpsSliderMax = 360.0f;

            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::SliderFloat("Target FPS##xefg", &xefgFpsTarget, 30.0f, fpsSliderMax, "%.0f FPS", ImGuiSliderFlags_AlwaysClamp))
            {
                config->FGXeFGFramerateTargetDMFG = xefgFpsTarget;
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                config->SaveIni();
            }

            ShowTooltip("Presented FPS to aim for, never above the FPS limit.\n"
                        "Dynamic MFG will modulate multipliers between 2X and your cap to hold this target.");

            // The cap picks from 2X up, it needs a higher Frame Gen setting
            const bool targetAsCap = config->FGXeFGTargetAsCapDMFG.value_or_default() && !dynamicOnOff;

            if (!dynamicOnOff)
            {
                ImGui::SameLine(0.0f, 16.0f);

                if (bool cap = targetAsCap; ImGui::Checkbox("Use as FPS limit##xefg", &cap))
                {
                    config->FGXeFGTargetAsCapDMFG = cap;
                    if (!cap)
                        state.xefgDynamicCapFps = 0.0f;
                }

                ShowTooltip("Also limits FPS to the target and uses the lowest\n"
                            "multiplier that reaches it.");
            }

            // The cap holds the target with its own count logic
            ImGui::BeginDisabled(targetAsCap);

            const char* roundings[] = { "At most target", "Around target", "At least target" };
            int rounding = std::clamp(config->FGXeFGRoundingDMFG.value_or_default(), 0, 2);

            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::Combo("##xefgRounding", &rounding, roundings, IM_ARRAYSIZE(roundings)))
                config->FGXeFGRoundingDMFG = rounding;

            ShowTooltip("Where FPS may land, as multipliers only come in steps:\n"
                        "at most, around or at least the target FPS.");

            // At 2X, 1X is the only other step
            if (!dynamicOnOff)
            {
                ImGui::SameLine(0.0f, 16.0f);

                if (bool allow1X = config->FGXeFGDynamicAllow1X.value_or_default();
                    ImGui::Checkbox("Allow 1X##xefg", &allow1X))
                {
                    config->FGXeFGDynamicAllow1X = allow1X;
                }

                ShowTooltip("Turns frame generation off when the game\n"
                            "alone gets close enough to the target.");
            }

            ImGui::EndDisabled();

            float minBaseFps = config->FGXeFGMinBaseFps.value_or_default();
            ImGui::SetNextItemWidth(150.0f * menuResScale);
            if (ImGui::SliderFloat("Base FPS Guard##xefg", &minBaseFps, 30.0f, 90.0f, "%.0f FPS", ImGuiSliderFlags_AlwaysClamp))
            {
                config->FGXeFGMinBaseFps = minBaseFps;
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                config->SaveIni();
            }
            GnuUi::HelpWithLiveAdvice(
                "Prevents high multipliers (3X+) when native base FPS dips below this floor, keeping input latency snappy (recommended: 45 FPS).",
                [&]() -> std::string
                {
                    const double baseFps = state.lastFGFrameTime > 0.0 ? (1000.0 / state.lastFGFrameTime) : 0.0;
                    if (baseFps <= 0.0)
                        return std::format("Live output: Floor set to {:.0f} FPS (collecting base frame samples).",
                                           minBaseFps);
                    if (state.adfgClamped || baseFps < minBaseFps)
                        return std::format("Live output: Base ~{:.1f} FPS < {:.0f} FPS floor -> clamped down to avoid sluggish latency. Lower floor toward 35-40 if GPU load is normally heavy.",
                                           baseFps, minBaseFps);
                    return std::format("Live output: Base ~{:.1f} FPS comfortably above {:.0f} FPS floor (raise to 55-60 for faster competitive feel).",
                                       baseFps, minBaseFps);
                });
        }

        bool fgDV = config->FGXeFGDebugView.value_or_default();
        if (ImGui::Checkbox("Debug View##2", &fgDV))
        {
            config->FGXeFGDebugView = fgDV;

            if (config->FGXeFGDebugView.value_or_default())
            {
                state.fgChanged = true;
                LOG_DEBUG("DebugView set FGChanged");
            }
        }
        ShowTooltip("Enable XeFG Debug view");

        ImGui::EndDisabled();

        ImGui::SameLine(0.0f, 16.0f);
        bool fgBorderless = config->FGXeFGForceBorderless.value_or_default();
        if (ImGui::Checkbox("Force Borderless", &fgBorderless))
            config->FGXeFGForceBorderless = fgBorderless;

        ShowTooltip("Forces Borderless display mode\n\n"
                    "For best results, set fullscreen \n"
                    "resolution to your display resolution\n"
                    "Might cause some instability issues.\n\n"
                    "NEEDS GAME RESTART TO BE ACTIVE!");

        ImGui::SameLine(0.0f, 16.0f);
        ImGui::BeginDisabled(!fgOutput->IsUsingHudlessAny() || XeFGProxy::SetUiCompositionState() == nullptr);
        bool fgCompositeUI = config->FGXeFGUIComposition.value_or_default();
        if (ImGui::Checkbox("UI Composition", &fgCompositeUI))
            config->FGXeFGUIComposition = fgCompositeUI;

        ShowTooltip("Disable HUD/UI interpolation\n"
                    "Reverts back to previous XeFG 2 behaviour\n\n"
                    "Fixes artifacting transparent HUD/UI");
        ImGui::EndDisabled();

        // Disable this for now
        // ImGui::SameLine(0.0f, 16.0f);
        // ImGui::Checkbox("Only Generated##2", &state.fgOnlyGenerated);
        // ShowTooltip("Display only XeFG generated frames");

        ImGui::Spacing();
        if (auto ch = ScopedCollapsingHeader("Extended XeFG Settings"); ch.IsHeaderOpen())
        {
            ImGui::Spacing();
            if (ImGui::TreeNode("Rectangle Settings"))
            {
                ImGui::PushItemWidth(95.0f * menuResScale);
                int rectLeft = config->FGRectLeft.value_or(0);
                if (ImGui::InputInt("Rect Left##2", &rectLeft))
                    config->FGRectLeft = rectLeft;

                ImGui::SameLine(0.0f, 16.0f);
                int rectTop = config->FGRectTop.value_or(0);
                if (ImGui::InputInt("Rect Top##2", &rectTop))
                    config->FGRectTop = rectTop;

                int rectWidth = config->FGRectWidth.value_or(0);
                if (ImGui::InputInt("Rect Width##2", &rectWidth))
                    config->FGRectWidth = rectWidth;

                ImGui::SameLine(0.0f, 16.0f);
                int rectHeight = config->FGRectHeight.value_or(0);
                if (ImGui::InputInt("Rect Height##2", &rectHeight))
                    config->FGRectHeight = rectHeight;

                ImGui::PopItemWidth();
                ShowTooltip("Frame generation rectangle, adjust for letterboxed content##2");

                ImGui::BeginDisabled(!config->FGRectLeft.has_value() && !config->FGRectTop.has_value() &&
                                     !config->FGRectWidth.has_value() && !config->FGRectHeight.has_value());

                if (ImGui::Button("Reset FG Rect##2"))
                {
                    config->FGRectLeft.reset();
                    config->FGRectTop.reset();
                    config->FGRectWidth.reset();
                    config->FGRectHeight.reset();
                }

                ShowTooltip("Resets Frame generation rectangle##2");

                ImGui::EndDisabled();
                ImGui::TreePop();
            }

            ImGui::Spacing();
            GnuUi::SectionHeader("Engine Initialization (Restart Required)");
            ImGui::TextDisabled("Startup-allocated parameters. Changes are saved to OptiScaler.ini and apply on next launch.");
            ImGui::Spacing();

            // 1. Max Interpolated Frames (Ceiling Cap)
            const char* capLabels[] = {
                "2X (Max 1 Frame)",
                "3X (Max 2 Frames)",
                "4X (Max 3 Frames)",
                "6X (Max 5 Frames - Default)",
                "8X (Max 7 Frames)",
                "10X (Max 9 Frames - High-Refresh)"
            };
            const int capValues[] = { 1, 2, 3, 5, 7, 9 };

            int currentCeiling = std::clamp(config->FGXeFGMaxInterpolatedFrames.value_or(5), 1, 9);
            int currentCapIdx = 3;
            for (int i = 0; i < IM_ARRAYSIZE(capValues); ++i)
            {
                if (capValues[i] == currentCeiling)
                {
                    currentCapIdx = i;
                    break;
                }
            }

            ImGui::SetNextItemWidth(220.0f * menuResScale);
            if (ImGui::Combo("Max Frame Cap##xefgCeiling", &currentCapIdx, capLabels, IM_ARRAYSIZE(capLabels)))
            {
                config->FGXeFGMaxInterpolatedFrames = capValues[currentCapIdx];
                config->SaveIni();
            }
            GnuUi::HelpWithLiveAdvice(
                "Configures [XeFG] MaxInterpolatedFrames at startup to size swapchain history buffers (recommended: 5 [6X], or 3 [4X] on tight VRAM). Requires restart.",
                [&]() -> std::string
                {
                    const auto fs = FrameStats::Compute();
                    if (refreshRate > 0 && refreshRate <= 144 && currentCeiling > 3)
                        return std::format("Live output: {} Hz display detected (avg {:.1f} FPS). Lowering cap to 4X (3 frames) saves swapchain VRAM with zero loss below 144 Hz.",
                                           refreshRate, fs.samples >= 30 ? fs.avgFps : 0.0f);
                    if (refreshRate >= 240 && currentCeiling < 5)
                        return std::format("Live output: {} Hz high-refresh panel detected. Raise to 6X (5 frames) or 8X+ to saturate refresh rate.",
                                           refreshRate);
                    return fs.samples >= 30
                               ? std::format("Live output: {}X ceiling configured ({} Hz display, avg {:.1f} FPS).",
                                             currentCeiling + 1, refreshRate, fs.avgFps)
                               : std::format("Live output: {}X ceiling ({} max interpolated frames) active.",
                                             currentCeiling + 1, currentCeiling);
                });

            ImGui::SameLine();
            ImGui::TextColored(StatusWarn(), "[Restart Required]");

            // 2. XeFG Depth Inverted (auto-defaults to enabled for Unreal Engine)
            bool depthInverted = config->FGXeFGDepthInverted.value_or(State::Instance().gameEngine == GameEngineType::Unreal);
            if (GnuUi::Checkbox("Inverted Depth##xefgInit", &depthInverted))
            {
                config->FGXeFGDepthInverted = depthInverted;
                config->SaveIni();
            }
            GnuUi::Help("Inverts depth buffer values for XeFG. Must match game depth direction. Requires game restart.");

            ImGui::SameLine(0.0f, 16.0f);
            // 3. Jittered Motion Vectors
            bool jitteredMVs = config->FGXeFGJitteredMV.value_or_default();
            if (GnuUi::Checkbox("Jittered Motion Vectors##xefgInit", &jitteredMVs))
            {
                config->FGXeFGJitteredMV = jitteredMVs;
                config->SaveIni();
            }
            GnuUi::Help("Tells XeFG that motion vectors contain camera jitter. Requires game restart.");

            ImGui::SameLine(0.0f, 16.0f);
            // 4. High-Res Motion Vectors
            bool highResMVs = config->FGXeFGHighResMV.value_or_default();
            if (GnuUi::Checkbox("High-Res Motion Vectors##xefgInit", &highResMVs))
            {
                config->FGXeFGHighResMV = highResMVs;
                config->SaveIni();
            }
            GnuUi::Help("Informs XeFG that motion vectors are at display resolution. Requires game restart.");

            ImGui::Spacing();
            ImGui::Spacing();
        }
    }

    // DLSSG controls
    if (auto dlssg = state.CurrentFG(); ScopedCard::Shows("fg_dlssg") && state.activeFgOutput == FGOutput::DLSSG &&
                                        state.activeFgInput != FGInput::NoFG && state.FGSwapchainExists() &&
                                        StreamlineProxy::LoadStreamline() && dlssg)
    {
        ScopedCard card { "DLSSG Settings" };

        if (state.activeFgNvngx == FGNvngxReplacement::None && (state.hdrOutputActive && outputIsHdr))
        {
            if (state.currentSwapchainDesc.BufferDesc.Format >= DXGI_FORMAT_R32G32B32A32_TYPELESS &&
                state.currentSwapchainDesc.BufferDesc.Format <= DXGI_FORMAT_R16G16B16A16_SINT)
            {
                ImGui::TextColored(StatusError(), "DLSSG only supports HDR10");
            }
        }

        ImGui::Text("Current DLSSG state:");
        ImGui::SameLine();
        if (auto count = state.dlssgDetectedInterpolationCount; count > 0)
        {
            ImGui::TextColored(toneMapColor(ImVec4(0.f, 1.f, 0.25f, 1.f)), std::format("ON {}x", count + 1).c_str());
        }
        else
        {
            ImGui::TextColored(StatusError(), "OFF");
        }

        const int maxDlssg =
            std::max({ dlssg->GetMaxInterpolationCount(), config->FGDLSSGInterpolationCount.value_or(1), 3 });
        RenderFGModeSlider(ctx, "Frame Gen##dlssg", maxDlssg,
                           &config->FGDLSSGInterpolationCount);
        RenderSharedDynamicFGControls(menuResScale, "##dlssgDyn", dlssg);

        if (dlssg->GetMaxInterpolationCount() > 1)
        {
            if (dlssg->GetDMFGSupport())
            {
                ImGui::SameLine(0.0f, 16.0f);

                if (bool dynamicMFG = config->FGDLSSGForceDMFG.value_or_default();
                    ImGui::Checkbox("Force Dynamic MFG", &dynamicMFG))
                {
                    config->FGDLSSGForceDMFG = dynamicMFG;
                    state.fgChanged = true;
                }

                ImGui::BeginDisabled(!config->FGDLSSGForceDMFG.value_or_default());
                static float fpsTarget = config->FGDLSSGFramerateTargetDMFG.value_or_default();

                // Re-sync with the config when the slider isn't in use
                if (!ImGui::IsItemActive() && config->FGDLSSGFramerateTargetDMFG.value_or_default() != fpsTarget)
                    fpsTarget = config->FGDLSSGFramerateTargetDMFG.value_or_default();

                float fpsSliderMax = (float) std::max(200, refreshRate);
                ImGui::SliderFloat("DMFG FPS Target", &fpsTarget, 0, fpsSliderMax, "%.0f");

                ShowTooltip("An active limit of 0 means auto-detect the display refresh rate");

                if (ImGui::Button("Apply Target"))
                {
                    config->FGDLSSGFramerateTargetDMFG = fpsTarget;
                }

                ImGui::SameLine(0.0f, 16.0f);

                if (ImGui::Button("Reset Target"))
                {
                    fpsTarget = 0.0f;
                    config->FGDLSSGFramerateTargetDMFG.reset();
                }

                ImGui::EndDisabled();
            }
        }

        bool useGamesMarkers = config->FGDLSSGUseGamesReflexMarkers.value_or_default();
        // Vulkan games' markers don't reach OptiScaler's Streamline
        ImGui::BeginDisabled(!ReflexHooks::gameIsSendingMarkers() || state.swapchainApi == API::Vulkan);
        if (ImGui::Checkbox("Use Game's Reflex Markers", &useGamesMarkers))
        {
            config->FGDLSSGUseGamesReflexMarkers = useGamesMarkers;
            LOG_DEBUG("Changed set FGDLSSGUseGamesReflexMarkers: {}", useGamesMarkers);
        }
        ImGui::EndDisabled();

        bool useGameDlssgDll = config->FGDLSSGUseGameDll.value_or_default();
        if (ImGui::Checkbox("Use Game's DLSS-G DLL", &useGameDlssgDll))
        {
            config->FGDLSSGUseGameDll = useGameDlssgDll;
            LOG_DEBUG("Changed FGDLSSGUseGameDll: {}", useGameDlssgDll);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Prefer the game's bundled nvngx_dlssg.dll instead of NGX's downloaded OTA version (requires restart).");

        if (state.slGsyncOff != -1 || state.slVsyncOn != -1 || state.slIndependentFlip != -1)
        {
            const char* gsyncText = state.slGsyncOff == -1 ? "?" : (state.slGsyncOff == 0 ? "On" : "Off");
            const char* vsyncText = state.slVsyncOn == -1 ? "?" : (state.slVsyncOn != 0 ? "On" : "Off");
            const char* flipText = state.slIndependentFlip == -1 ? "?" : (state.slIndependentFlip != 0 ? "iFlip" : "Composed");
            ImGui::TextDisabled("Display: G-SYNC %s (drops: %d) | V-Sync %s | %s%s%s", gsyncText, state.slGsyncSwitches,
                                vsyncText, flipText, state.slDrsVsync[0] != 0 ? " | DRS: " : "",
                                state.slDrsVsync[0] != 0 ? state.slDrsVsync : "");
        }
    }

    if (ScopedCard::Shows("fg_meter_speckle"))
    {
        ScopedCard card { "FG Diagnostics & Pre-Upscaler Cleanup" };

        bool fgMeter = config->FGMeter.value_or_default();
        if (ImGui::Checkbox("Frame Generation Meter", &fgMeter))
            config->FGMeter = fgMeter;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Hooks the real swapchain Present to measure shown vs rendered FPS, pacing, duplicates, queued frames, and tear risk.");

        if (fgMeter)
        {
            const FGMeter::Snapshot m = FGMeter::Get();
            if (m.valid)
            {
                ImGui::Text("Shown: %.0f fps | Rendered: %.1f fps (x%.2f) | Queued: %d", m.shownFps, m.renderedFps,
                            m.multiplier, m.queued);
                ImGui::TextDisabled("On time: %.0f%% | Stacked: %.0f%% | Late: %.0f%% | Tear risk: %.0f%%",
                                    m.onTime * 100.0, m.stacked * 100.0, m.late * 100.0, m.tearRisk * 100.0);
                if (m.duplicatesKnown)
                    ImGui::TextDisabled("Duplicate frames: %.0f%% | Refresh: %.0f Hz", m.duplicates * 100.0, m.refresh);
                else
                    ImGui::TextDisabled("Duplicate frames: n/a (scene still) | Refresh: %.0f Hz", m.refresh);
            }
            else
            {
                ImGui::TextDisabled("Waiting for frame delivery samples...");
            }
        }

        ImGui::Separator();

        bool speckleCleanup = config->FGSpeckleCleanup.value_or_default();
        if (ImGui::Checkbox("Speckle Cleanup (Pre-Upscaler RT-AO)", &speckleCleanup))
            config->FGSpeckleCleanup = speckleCleanup;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Removes ray-traced AO checkerboard dots on fast camera turns before upscaling/FG while preserving foliage and silhouettes.");

        if (speckleCleanup)
        {
            float strength = config->FGSpeckleCleanupStrength.value_or_default();
            if (ImGui::SliderFloat("Cleanup Strength", &strength, 0.0f, 1.0f, "%.2f"))
                config->FGSpeckleCleanupStrength = strength;

            bool debugView = config->FGSpeckleCleanupDebug.value_or_default();
            if (ImGui::Checkbox("Speckle Debug View", &debugView))
                config->FGSpeckleCleanupDebug = debugView;
        }
    }

    if (auto reprojectionOutput = state.CurrentFG();
        ScopedCard::Shows("fg_reprojection") && reprojectionOutput && reprojectionOutput->HasReprojection())
    {
        ScopedCard card { "Reprojection Settings" };

        if (auto* rp = reprojectionOutput->GetReproject(); reprojectionOutput->IsActive() && rp && rp->IsCalibrating())
        {
            ImGui::TextColored(StatusWarn(), "Calibrating mouse sensitivity (fit %.0f%% - move camera)",
                               rp->CalibrationFit() * 100.0f);
        }
        else if (reprojectionOutput->IsActive() && reprojectionOutput->IsReprojectionActive())
        {
            auto* rp = reprojectionOutput->GetReproject();
            ImGui::Text("Updated camera rotation by: %.1fms",
                        (float) reprojectionOutput->GetLastTimeSinceSimStartNs() / 1'000'000.f);
            if (rp)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("(Warp: %.2f deg | Fit: %.0f%% | %s | %.2f ms GPU)", rp->LastWarpDeg(),
                                    rp->CalibrationFit() * 100.0f, rp->IsLateLatchActive() ? "Late Latch" : "CPU",
                                    state.lastReprojectGpuMs.load(std::memory_order_relaxed));
                if (rp->IsThirdPersonProtected())
                    ImGui::TextDisabled("3rd person: character silhouette masked");
            }
        }
        else if (reprojectionOutput->IsActive() && reprojectionOutput->GetReproject() &&
                 reprojectionOutput->GetReproject()->IsCursorPaused())
        {
            ImGui::TextColored(StatusWarn(), "Paused (cursor visible)");
        }
        else if (reprojectionOutput->IsActive() && reprojectionOutput->GetReproject() &&
                 reprojectionOutput->GetReproject()->IsBypassed())
        {
            ImGui::TextColored(StatusWarn(), "Paused, 3rd person detected");
        }
        else
        {
            ImGui::TextDisabled("Not updating camera rotation");
        }

        if (state.activeFgOutput == FGOutput::Reprojection)
        {
            RenderFGModeSlider(ctx, "Reprojection##mode", 0, nullptr);
        }
        else
        {
            bool reprojectionActive = config->FGReprojectionEnabled.value_or_default();
            if (ImGui::Checkbox("Active##5", &reprojectionActive))
            {
                config->FGReprojectionEnabled = reprojectionActive;
                LOG_DEBUG("Reprojection enabled: {}", reprojectionActive);
            }
            ShowTooltip("Enable reprojection");
        }

        ImGui::SameLine();

        ImGui::Checkbox("Show static elements", &state.fgHudlessCompare);
        ShowTooltip("For fine tuning the depth cutoff\n"
                    "Shows UI and depth cutoff areas\n"
                    "Adjust depth cutoff so that only stuff like your gun and hands are marked");

        ImGui::Spacing();

        // clang-format off
        static std::vector<MenuOption<ReprojectionFill>> fillModes = {
            { ReprojectionFill::SoftEdge, "Soft edge" },
            { ReprojectionFill::StrechEdge, "Strech edge" },
            { ReprojectionFill::Dithering, "Dithering" },
            { ReprojectionFill::Noise, "Noise" },
            { ReprojectionFill::Debug, "Debug" }
        };
        // clang-format on

        // need to have a value before combo
        if (!config->ReprojectionFillMode.has_value())
            config->ReprojectionFillMode = config->ReprojectionFillMode.value_or_default();

        PopulateCombo("Edge fill mode", config->ReprojectionFillMode, fillModes);
        ShowTooltip("Soft edge and strech fill the screen edges with the edge pixels,\n"
                    "soft edge blurs them more the further out it goes\n"
                    "Dither and noise use the unprojected image as fill\n"
                    "and then some blending on the edges to fool the eye");

        float cutoff = config->ReprojectionDepthCutoff.value_or_default();
        if (ImGui::SliderFloat("Depth cutoff", &cutoff, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_Logarithmic))
            config->ReprojectionDepthCutoff = cutoff;
        ShowTooltip("Selects how many elements close to the camera\n"
                    "should be shown over the reprojected image.\n"
                    "This prevents your gun from being moved in weird ways.\n\n"
                    "Use \"Show static elements\" to help you adjust it\n"
                    "Unreal Engine games are usually around 0.10\n"
                    "Cyberpunk is around 0.02");

        uint32_t cutoffExpandPx = config->ReprojectionCutoffExpand.value_or_default();
        if (SliderUInt("Cutoff expand", &cutoffExpandPx, 0, 8))
            config->ReprojectionCutoffExpand = cutoffExpandPx;
        ShowTooltip("Expands the cutoff area by this many depth pixels\n"
                    "Use only when you see an outline left by the cutoff process");

        if (bool lateLatch = config->ReprojectionLateLatch.value_or_default();
            ImGui::Checkbox("Late latch mouse", &lateLatch))
        {
            config->ReprojectionLateLatch = lateLatch;
        }
        ShowTooltip("Reads the mouse right when the GPU starts the reprojection\n"
                    "instead of when the frame is presented on the CPU.\n"
                    "Lowers latency, especially when GPU bound");

        if (bool directionCache = config->ReprojectionDirectionCache.value_or_default();
            ImGui::Checkbox("Direction cache", &directionCache))
        {
            config->ReprojectionDirectionCache = directionCache;
        }
        ShowTooltip("Remembers what was around the camera in previous frames\n"
                    "and uses it to fill the screen edges and the area under your hands.\n"
                    "Edge fill mode is only used where the cache has nothing.\n"
                    "Shown with a blue tint in debug mode");

        const auto reproject = reprojectionOutput->GetReproject();
        const bool hasMotionStats = reproject && reproject->HasMotionStats();

        bool parallaxAuto = config->ReprojectionParallaxAuto.value_or_default();
        const float parallaxRowStart = ImGui::GetCursorPosX();

        if (ImGui::Checkbox("Auto##parallax", &parallaxAuto))
            config->ReprojectionParallaxAuto = parallaxAuto;
        ShowTooltip("Estimates the parallax scale from the game's motion vectors\n"
                    "Needs some walking around, until then the cache only follows rotation");

        ImGui::SameLine();

        // The checkbox takes part of the row, the slider gets what is left so the label still fits
        const float parallaxSliderWidth = ImGui::CalcItemWidth() - (ImGui::GetCursorPosX() - parallaxRowStart);

        if (parallaxAuto)
        {
            float estimate = reproject ? reproject->ParallaxScaleEstimate() : 0.0f;

            ImGui::BeginDisabled();
            ImGui::SetNextItemWidth(parallaxSliderWidth);
            ImGui::SliderFloat("Cache parallax scale", &estimate, 0.0f, 10000.0f,
                               estimate > 0.0f ? "%.1f"
                                               : (hasMotionStats ? "Estimating..." : "No usable motion vectors"),
                               ImGuiSliderFlags_Logarithmic);
            ImGui::EndDisabled();
        }
        else
        {
            float parallaxScale = config->ReprojectionParallaxScale.value_or_default();
            ImGui::SetNextItemWidth(parallaxSliderWidth);
            if (ImGui::SliderFloat("Cache parallax scale", &parallaxScale, 0.0f, 10000.0f, "%.1f",
                                   ImGuiSliderFlags_Logarithmic))
            {
                config->ReprojectionParallaxScale = parallaxScale;
            }
        }
        ShowTooltip("Converts depth distances into the units of the camera position\n"
                    "so the cache can follow the camera when you walk.\n"
                    "0 = only follow rotation\n"
                    "Wrong values make the cache fill wobble while walking\n"
                    "Also used by the 3rd person detection\n"
                    "Unreal Engine is usually around 1000");

        if (bool thirdPersonDetection = config->ReprojectionThirdPersonDetection.value_or_default();
            ImGui::Checkbox("Pause in 3rd person", &thirdPersonDetection))
        {
            config->ReprojectionThirdPersonDetection = thirdPersonDetection;
        }
        ShowTooltip("Reprojection would swing the character around with the camera,\n"
                    "so it gets paused while something in the middle of the screen follows the camera.\n"
                    "Uses the game's motion vectors and the cache parallax scale.\n"
                    "Vehicle cockpits can count as 3rd person too.\n"
                    "Disable to keep reprojection always active");

        if (bool thirdPersonProtect = config->ReprojectionThirdPersonProtect.value_or_default();
            ImGui::Checkbox("3rd-Person Character Protection", &thirdPersonProtect))
        {
            config->ReprojectionThirdPersonProtect = thirdPersonProtect;
        }
        ShowTooltip("Instead of pausing in 3rd person, masks the character using the estimated\n"
                    "orbit pivot depth so the background still reprojects with lower latency.");

        float nearExclusion = config->ReprojectionNearExclusion.value_or_default();
        if (ImGui::SliderFloat("1st-Person Near Exclusion (m)", &nearExclusion, 0.0f, 2.5f, "%.2f"))
            config->ReprojectionNearExclusion = nearExclusion;
        ShowTooltip("Excludes near foreground objects (hands/weapons) from warping in 1st person.\n0 = off");

        if (bool followCamera = config->ReprojectionFollowCamera.value_or_default();
            ImGui::Checkbox("Follow Camera (Gamepad)", &followCamera))
        {
            config->ReprojectionFollowCamera = followCamera;
        }
        ShowTooltip("Extrapolates camera rotation when the mouse is still to smooth gamepad stick turns.");

        if (bool pauseOnCursor = config->ReprojectionPauseOnCursor.value_or_default();
            ImGui::Checkbox("Pause While Cursor Visible", &pauseOnCursor))
        {
            config->ReprojectionPauseOnCursor = pauseOnCursor;
        }
        ShowTooltip("Automatically pauses reprojection while a mouse cursor is visible (menus/inventory).");

        float maxAngleDeg = config->ReprojectionMaxAngleDeg.value_or_default();
        if (ImGui::SliderFloat("Max Warp Angle (deg)", &maxAngleDeg, 2.0f, 25.0f, "%.1f"))
            config->ReprojectionMaxAngleDeg = maxAngleDeg;
        ShowTooltip("Clamps maximum single-frame CPU warp angle to prevent edge smearing.");

        ImGui::SameLine();

        if (!hasMotionStats)
        {
            ImGui::TextDisabled("(no usable motion vectors)");
        }
        else if (reproject->ParallaxScale() <= 0.0f)
        {
            ImGui::TextDisabled("(needs the parallax scale)");
        }
        else if (reproject->ThirdPersonDetected())
        {
            ImGui::TextColored(StatusWarn(), "3rd person detected (%.2f, orbit %.2f)", reproject->ThirdPersonScore(),
                               reproject->OrbitScore());
        }
        else
        {
            ImGui::TextDisabled("1st person (%.2f, orbit %.2f)", reproject->ThirdPersonScore(),
                                reproject->OrbitScore());
        }
    }

    // OptiFG
    if (ScopedCard::Shows("fg_optifg") && state.api != API::Vulkan && state.currentFGSwapchain != nullptr &&
        state.activeFgInput == FGInput::Upscaler)
    {
        ScopedCard card { "OptiFG Settings" };

        if (currentFeature != nullptr && !currentFeature->IsFrozen() &&
            ((state.activeFgOutput == FGOutput::FSRFG && FfxApiProxy::IsFGReady()) ||
             (state.activeFgOutput == FGOutput::XeFG && XeFGProxy::Module() != nullptr) ||
             (state.activeFgOutput == FGOutput::DLSSG && StreamlineProxy::Module() != nullptr) ||
             state.activeFgOutput == FGOutput::Reprojection))
        {
            const bool dx11HudfixTracking = state.swapchainInteropApi == SwapchainInteropApi::Dx11wDx12;
            const bool hudfixTrackingSupported =
                !Config::Instance()->FGDisableHUDFix.value_or_default() &&
                (state.swapchainInteropApi == SwapchainInteropApi::None || dx11HudfixTracking);

            if (hudfixTrackingSupported)
            {
                bool fgHudfix = config->FGHUDFix.value_or_default();

                if (ImGui::Checkbox("HUDFix", &fgHudfix))
                {
                    config->FGHUDFix = fgHudfix;
                    LOG_DEBUG("Enabled set FGHUDFix: {}", fgHudfix);
                    state.clearCapturedHudlesses = true;
                    state.fgChanged = true;
                }

                ShowTooltip("Enable HUD stability fix, might cause crashes!");

                ImGui::BeginDisabled(!config->FGHUDFix.value_or_default());

                ImGui::SameLine(0.0f, 16.0f);
                ImGui::PushItemWidth(95.0f * menuResScale);
                int hudFixLimit = config->FGHUDLimit.value_or_default();
                if (ImGui::InputInt("Limit", &hudFixLimit))
                {
                    if (hudFixLimit < 1)
                        hudFixLimit = 1;
                    else if (hudFixLimit > 999)
                        hudFixLimit = 999;

                    config->FGHUDLimit = hudFixLimit;
                    LOG_DEBUG("Enabled set FGHUDLimit: {}", hudFixLimit);
                }
                ShowTooltip("Delay HUDless capture, high values might cause crash!");

                ImGui::SameLine(0.0f, 16.0f);
                if (ImGui::Button("Res##2"))
                    _showHudlessWindow = !_showHudlessWindow;

                ImGui::EndDisabled();

                auto hudExtended = config->FGHUDFixExtended.value_or_default();
                if (ImGui::Checkbox("Extended", &hudExtended))
                {
                    LOG_DEBUG("Enabled set FGHUDFixExtended: {}", hudExtended);
                    config->FGHUDFixExtended = hudExtended;
                }
                ShowTooltip("Extended format checks for possible HUDless\nMight cause crashes and slowdowns!");
                ImGui::SameLine(0.0f, 16.0f);

                ImGui::BeginDisabled(!config->FGHUDFix.value_or_default());

                auto immediate = config->FGImmediateCapture.value_or_default();
                if (ImGui::Checkbox("Immediate Capture", &immediate))
                {
                    LOG_DEBUG("Enabled set FGImmediateCapture: {}", immediate);
                    config->FGImmediateCapture = immediate;
                }
                ShowTooltip("Enables capturing of resources before shader execution.\nIncrease HUDless "
                            "capture chances, but might cause capturing of unnecessary resources.");

                ImGui::PopItemWidth();

                ImGui::EndDisabled();

                bool zeroCopy = config->FGZeroCopyHudless.value_or_default();
                if (ImGui::Checkbox("Zero-Copy HUDless", &zeroCopy))
                    config->FGZeroCopyHudless = zeroCopy;
                GnuUi::HelpWithLiveAdvice(
                    "Passes swapchain-sized matching-format HUDless buffers straight to FG without a full-screen GPU copy.",
                    [&]() -> std::string
                    {
                        const auto fs = FrameStats::Compute();
                        if (config->FGImmediateCapture.value_or_default() || state.fgHudlessCompare)
                            return "Live output: Inactive right now because Immediate Capture or HUDless Compare is enabled.";
                        if (zeroCopy)
                            return fs.samples >= 30
                                       ? std::format("Live output: Avg {:.1f} FPS (1% low {:.1f}). Recommended On if image is clean; disable if UI bleeds or flickers.",
                                                     fs.avgFps, fs.low1Fps)
                                       : "Live output: Enabled. Disable if UI elements flicker or tear in generated frames.";
                        return fs.samples >= 30 && state.lastFGFrameTime > 12.0
                                   ? std::format("Live output: Frame time {:.1f} ms. Try enabling to save a full-res copy pass (keep Off if HUD flickers).",
                                                 state.lastFGFrameTime)
                                   : "Live output: Recommended Off by default for stability; enable to shave GPU bandwidth on heavy scenes.";
                    },
                    "OptiFG.ZeroCopyHudless");

                ImGui::SameLine(0.0f, 16.0f);

                bool tileSkip = config->FGHudCopyTileSkip.value_or_default();
                if (ImGui::Checkbox("HudCopy Tile Skip", &tileSkip))
                    config->FGHudCopyTileSkip = tileSkip;
                GnuUi::HelpWithLiveAdvice(
                    "Uses a 16x16 super-tile activity mask in HudCopy to skip static non-HUD regions and identical writes.",
                    [&]() -> std::string
                    {
                        if (!tileSkip)
                            return "Live output: Recommended On. Enable to reduce HudCopy shader cost on large displays.";
                        return state.lastUpscalerGpuMs > 0.0
                                   ? std::format("Live output: Optimal (On). Disable only if subtle HUD edges miss updates.")
                                   : "Live output: Optimal (On) for lower FG UI composition overhead.";
                    },
                    "OptiFG.HudCopyTileSkip");

                ImGui::SameLine(0.0f, 16.0f);

                bool debugAsyncHudCopy = config->FGDebugAsyncHudCopy.value_or_default();
                if (ImGui::Checkbox("Debug Async HudCopy", &debugAsyncHudCopy))
                    config->FGDebugAsyncHudCopy = debugAsyncHudCopy;
                GnuUi::HelpWithLiveAdvice(
                    "[Debug] Opt-in 3-submit async compute staging for XeFG HudCopy instead of batched direct submission.",
                    [&]() -> std::string
                    {
                        const auto fs = FrameStats::Compute();
                        if (!debugAsyncHudCopy)
                            return "Live output: Optimal (Off). Batched direct submission avoids 3 full-res staging copies.";
                        return fs.samples >= 30
                                   ? std::format("Live output: Debug mode Active (Avg {:.1f} / 1% low {:.1f} FPS). Turn Off unless profiling async vs. batched.",
                                                 fs.avgFps, fs.low1Fps)
                                   : "Live output: Debug mode Active. Turn Off for normal play to eliminate extra copy/fence overhead.";
                    },
                    "OptiFG.DebugAsyncHudCopy");
            }

            bool depthScale = config->FGEnableDepthScale.value_or_default();
            if (ImGui::Checkbox("Scale Depth to fix DLSS RR", &depthScale))
                config->FGEnableDepthScale = depthScale;
            ShowTooltip("Fix for DLSS-D wrong depth inputs");

            bool resourceFlip = config->FGResourceFlip.value_or_default();
            if (ImGui::Checkbox("Flip (Unity)", &resourceFlip))
                config->FGResourceFlip = resourceFlip;
            ShowTooltip("Flip Velocity & Depth resources of Unity games");

            ImGui::SameLine(0.0f, 16.0f);

            bool hudlessFlip = config->FGHudlessFlip.value_or_default();
            if (ImGui::Checkbox("Flip HUDless", &hudlessFlip))
                config->FGHudlessFlip = hudlessFlip;
            ShowTooltip("Flip the HUDless texture\nGames can also request it with the Opti.Hudless.Flip parameter");

            ImGui::SameLine(0.0f, 16.0f);

            bool resourceFlipOffset = config->FGResourceFlipOffset.value_or_default();
            if (ImGui::Checkbox("Flip Use Offset", &resourceFlipOffset))
                config->FGResourceFlipOffset = resourceFlipOffset;
            ShowTooltip("Use height difference as offset");

            if (auto ch = ScopedCollapsingHeader("Advanced OptiFG Settings"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};

                ImGui::Spacing();

                auto disablehudfix = config->FGDisableHUDFix.value_or_default();
                {
                    if (ImGui::Checkbox("Disable HUDFix Resource Tracking", &disablehudfix))
                    {
                        config->FGDisableHUDFix = disablehudfix;
                        LOG_DEBUG("Enabled FGDisableHUDFix: {}", disablehudfix);
                    }
                    ShowTooltip("Disables HUDFix resource tracking and\n"
                                "reduces CPU overhead.\n"
                                "Useful for MLFG which deals well with the HUD.\n\n"
                                "After changing, please Save Settings and restart.");
                }

                if (hudfixTrackingSupported)
                {
                    ImGui::Spacing();

                    auto rb = config->FGResourceBlocking.value_or_default();
                    if (ImGui::Checkbox("Resource Blocking", &rb))
                    {
                        config->FGResourceBlocking = rb;
                        LOG_DEBUG("Enabled set FGResourceBlocking: {}", rb);
                    }
                    ShowTooltip("Block rarely used resources from using as HUDless \n"
                                "to prevent flickers and other issues\n\n"
                                "HUDfix enable/disable will reset the block list!");

                    ImGui::SameLine(0.0f, 16.0f);

                    auto rrc = config->FGRelaxedResolutionCheck.value_or_default();
                    if (ImGui::Checkbox("Relaxed Resource Check", &rrc))
                    {
                        config->FGRelaxedResolutionCheck = rrc;
                        LOG_DEBUG("Enabled set FGRelaxedResolutionCheck: {}", rrc);
                    }
                    ShowTooltip("Relax resolution checks for HUDless by 32 pixels \n"
                                "Helps games which use black borders for some \n"
                                "resolutions and screen ratios (e.g. Witcher 3)");

                    ImGui::BeginDisabled(state.fgResetCapturedResources);
                    ImGui::PushItemWidth(95.0f * menuResScale);
                    if (ImGui::Checkbox("FG Create List", &state.fgCaptureResources))
                    {
                        if (!state.fgCaptureResources)
                            config->FGHUDLimit = 1;
                        else
                            state.fgOnlyUseCapturedResources = false;
                    }

                    ImGui::SameLine(0.0f, 16.0f);
                    if (ImGui::Checkbox("FG Use List", &state.fgOnlyUseCapturedResources))
                    {
                        if (state.fgCaptureResources)
                        {
                            state.fgCaptureResources = false;
                            config->FGHUDLimit = 1;
                        }
                    }

                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::Text("(%d)", state.fgCapturedResourceCount);

                    ImGui::PopItemWidth();

                    ImGui::SameLine(0.0f, 16.0f);

                    if (ImGui::Button("Reset List"))
                    {
                        LOG_DEBUG("Resetting captured resource list");

                        state.fgResetCapturedResources = true;
                        state.fgOnlyUseCapturedResources = false;
                    }

                    ImGui::EndDisabled();

                    ImGui::Spacing();
                    ImGui::Spacing();
                    if (ImGui::TreeNode("Tracking Settings"))
                    {
                        ImGui::BeginDisabled(dx11HudfixTracking);

                        auto ath = config->FGAlwaysTrackHeaps.value_or_default();
                        if (ImGui::Checkbox("Always Track Heaps", &ath))
                        {
                            config->FGAlwaysTrackHeaps = ath;
                            LOG_DEBUG("Enabled set FGAlwaysTrackHeaps: {}", ath);
                        }
                        ImGui::EndDisabled();

                        ShowTooltip(dx11HudfixTracking
                                        ? "D3D12 only; not applicable to DX11."
                                        : "Always track resources, might cause performance issues\n, but also might "
                                          "fix HUDFix related crashes!");

                        ImGui::BeginDisabled(dx11HudfixTracking);
                        auto useShards = config->FGUseShards.value_or_default();
                        if (ImGui::Checkbox("Use Shards (HUDfix MT)", &useShards))
                            config->FGUseShards = useShards;
                        ImGui::EndDisabled();
                        GnuUi::HelpWithLiveAdvice(
                            "Splits D3D12 command-list and HUDless tracking across 16 cache-line-aligned shards to avoid global mutex contention.",
                            [&]() -> std::string
                            {
                                if (dx11HudfixTracking)
                                    return "Live output: D3D12 only; inactive on DX11.";
                                const auto fs = FrameStats::Compute();
                                if (useShards)
                                    return fs.samples >= 30
                                               ? std::format("Live output: Recommended (On). Avg {:.1f} FPS / 1% low {:.1f} FPS.",
                                                             fs.avgFps, fs.low1Fps)
                                               : "Live output: Recommended (On) for multi-threaded D3D12 draw recording.";
                                return "Live output: Off. Recommended to keep On to cut CPU lock contention on multithreaded engines.";
                            },
                            "OptiFG.UseShards");

                        auto disableRTV = config->FGHudfixDisableRTV.value_or_default();
                        if (ImGui::Checkbox("Disable RTV Tracking", &disableRTV))
                            config->FGHudfixDisableRTV = disableRTV;
                        ShowTooltip("Disable tracking of CreateRenderTargetView\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::SameLine(0.0f, 16.0f);

                        auto disableSRV = config->FGHudfixDisableSRV.value_or_default();
                        if (ImGui::Checkbox("Disable SRV Tracking", &disableSRV))
                            config->FGHudfixDisableSRV = disableSRV;
                        ShowTooltip("Disable tracking of CreateShaderResourceView\n"
                                    "This might help filtering of wrong HUDless resources");

                        auto disableUAV = config->FGHudfixDisableUAV.value_or_default();
                        if (ImGui::Checkbox("Disable UAV Tracking", &disableUAV))
                            config->FGHudfixDisableUAV = disableUAV;
                        ShowTooltip("Disable tracking of CreateUnorderedAccessView\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::SameLine(0.0f, 16.0f);

                        auto disableOM = config->FGHudfixDisableOM.value_or_default();
                        if (ImGui::Checkbox("Disable OM Tracking", &disableOM))
                            config->FGHudfixDisableOM = disableOM;
                        ShowTooltip("Disable tracking of OMSetRenderTargets\n"
                                    "This might help filtering of wrong HUDless resources");

                        auto disableSCR = config->FGHudfixDisableSCR.value_or_default();
                        if (ImGui::Checkbox("Disable SCR Tracking", &disableSCR))
                            config->FGHudfixDisableSCR = disableSCR;
                        ShowTooltip("Disable tracking of SetComputeRootDescriptorTable\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::SameLine(0.0f, 16.0f);

                        auto disableSGR = config->FGHudfixDisableSGR.value_or_default();
                        if (ImGui::Checkbox("Disable SGR Tracking", &disableSGR))
                            config->FGHudfixDisableSGR = disableSGR;
                        ShowTooltip("Disable tracking of SetGraphicsRootDescriptorTable\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::Spacing();

                        auto disableDI = config->FGHudfixDisableDI.value_or_default();
                        if (ImGui::Checkbox("Disable DI Tracking", &disableDI))
                            config->FGHudfixDisableDI = disableDI;
                        ShowTooltip("Disable tracking of DrawInstanced\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::SameLine(0.0f, 16.0f);

                        auto disableDII = config->FGHudfixDisableDII.value_or_default();
                        if (ImGui::Checkbox("Disable DII Tracking", &disableDII))
                            config->FGHudfixDisableDII = disableDII;
                        ShowTooltip("Disable tracking of DrawIndexedInstanced\n"
                                    "This might help filtering of wrong HUDless resources");

                        auto disableDispatch = config->FGHudfixDisableDispatch.value_or_default();
                        if (ImGui::Checkbox("Disable Dispatch Tracking", &disableDispatch))
                            config->FGHudfixDisableDispatch = disableDispatch;
                        ShowTooltip("Disable tracking of Dispatch\n"
                                    "This might help filtering of wrong HUDless resources");

                        ImGui::TreePop();
                    }
                }

                ImGui::Spacing();
                if (ImGui::TreeNode("Resource Settings"))
                {
                    bool makeMVCopies = config->FGMakeMVCopy.value_or_default();
                    if (ImGui::Checkbox("FG Make MV Copies", &makeMVCopies))
                        config->FGMakeMVCopy = makeMVCopies;
                    ShowTooltip("Make a copy of motion vectors to use with OptiFG\n"
                                "For preventing corruptions that might happen");

                    bool makeDepthCopies = config->FGMakeDepthCopy.value_or_default();
                    if (ImGui::Checkbox("FG Make Depth Copies", &makeDepthCopies))
                        config->FGMakeDepthCopy = makeDepthCopies;
                    ShowTooltip("Make a copy of depth to use with OptiFG\n"
                                "For preventing corruptions that might happen");

                    ImGui::PushItemWidth(115.0f * menuResScale);
                    float depthScaleMax = config->FGDepthScaleMax.value_or_default();
                    if (ImGui::InputFloat("FG Scale Depth Max", &depthScaleMax, 10.0f, 100.0f, "%.1f"))
                        config->FGDepthScaleMax = depthScaleMax;
                    ShowTooltip("Depth values will be divided to this value");
                    ImGui::PopItemWidth();

                    ImGui::TreePop();
                }

                ImGui::Spacing();
                if (ImGui::TreeNode("Syncing Settings"))
                {
                    bool useMutexForPresent = config->FGUseMutexForSwapchain.value_or_default();
                    if (ImGui::Checkbox("FG Use Mutex for Present", &useMutexForPresent))
                        config->FGUseMutexForSwapchain = useMutexForPresent;
                    ShowTooltip("Use mutex to prevent desync of FG and crashes\n"
                                "Disabling might improve the perf but decrease stability");

                    ImGui::TreePop();
                }

                ImGui::Spacing();
                ImGui::Spacing();
            }
        }
        else if (currentFeature == nullptr || currentFeature->IsFrozen())
        {
            ImGui::Text("Upscaler is not active"); // Probably never will be visible
        }
        else if (state.activeFgOutput == FGOutput::FSRFG && !FfxApiProxy::IsFGReady())
        {
            ImGui::TextColored(toneMapColor({ 1.0f, 0.0f, 0.0f, 1.0f }),
                               "amd_fidelityfx_dx12.dll is missing!"); // Probably never will be visible
        }
        else if (state.activeFgOutput == FGOutput::XeFG && XeFGProxy::Module() == nullptr)
        {
            ImGui::TextColored(toneMapColor({ 1.0f, 0.0f, 0.0f, 1.0f }),
                               "libxess_fg.dll is missing!"); // Probably never will be visible
        }
    }

    if (ScopedCard::Shows("fg_optifg") && state.api == API::Vulkan && state.currentVkFG != nullptr &&
        state.activeFgInput == FGInput::Upscaler)
    {
        ScopedCard card { "OptiFG Settings" };

        if (!config->FGDisableHUDFix.value_or_default())
        {
            bool fgHudfix = config->FGHUDFix.value_or_default();
            if (ImGui::Checkbox("HUDFix", &fgHudfix))
                config->FGHUDFix = fgHudfix;
            ShowTooltip("Enable HUD stability fix, might cause crashes!");

            ImGui::BeginDisabled(!fgHudfix);

            ImGui::SameLine(0.0f, 16.0f);
            ImGui::PushItemWidth(95.0f * menuResScale);
            int hudFixLimit = config->FGHUDLimit.value_or_default();
            if (ImGui::InputInt("Limit", &hudFixLimit))
                config->FGHUDLimit = std::clamp(hudFixLimit, 1, 999);
            ShowTooltip("Delay HUDless capture, high values might cause crash!");
            ImGui::PopItemWidth();

            ImGui::SameLine(0.0f, 16.0f);
            auto hudExtended = config->FGHUDFixExtended.value_or_default();
            if (ImGui::Checkbox("Extended", &hudExtended))
                config->FGHUDFixExtended = hudExtended;
            ShowTooltip("Accept HUDless candidates of any format");

            auto uiTexture = config->FGHUDFixUITexture.value_or_default();
            if (ImGui::Checkbox("UI Texture", &uiTexture))
                config->FGHUDFixUITexture = uiTexture;
            ShowTooltip("Use the UI texture the game blends on the frame in its last compute pass");

            const bool dlssgOutput = state.activeFgOutput == FGOutput::DLSSG;
            ImGui::BeginDisabled(!uiTexture || dlssgOutput);
            ImGui::SameLine(0.0f, 16.0f);

            auto uiUnblend = !dlssgOutput && config->FGHUDFixUIUnblend.value_or(true);
            if (ImGui::Checkbox("Unblend UI", &uiUnblend))
                config->FGHUDFixUIUnblend = uiUnblend;
            ShowTooltip("Rebuild the HUDless by removing the UI texture from the frame\n"
                        "FSR-FG gets the UI only this way, DLSSG takes the UI texture directly");

            ImGui::EndDisabled();

            ImGui::EndDisabled();
        }

        bool resourceFlip = config->FGResourceFlip.value_or_default();
        if (ImGui::Checkbox("Flip (Unity)", &resourceFlip))
            config->FGResourceFlip = resourceFlip;
        ShowTooltip("Flip Velocity & Depth resources of Unity games");

        ImGui::SameLine(0.0f, 16.0f);

        bool resourceFlipOffset = config->FGResourceFlipOffset.value_or_default();
        if (ImGui::Checkbox("Flip Use Offset", &resourceFlipOffset))
            config->FGResourceFlipOffset = resourceFlipOffset;
        ShowTooltip("Use height difference as offset");
    }

    const FGNvngxReplacement activeNvngxFg = state.activeFgNvngx;
    if (ScopedCard::Shows("fg_nvngx") && activeNvngxFg != FGNvngxReplacement::None)
    {
        ScopedCard card;

        if (activeNvngxFg == FGNvngxReplacement::Nukems)
        {
            SeparatorWithHelpMarker("Frame Generation (FSR3-FG via Nukem's DLSSG)",
                                    "Requires Nukem's dlssg_to_fsr3 dll");

            if (!state.nukemsFgFileAvailable)
            {
                ImGui::TextColored(StatusError(), "Please put dlssg_to_fsr3_amd_is_better.dll into OptiScaler folder");
            }
        }
        else if (activeNvngxFg == FGNvngxReplacement::Arturs)
        {
            SeparatorWithHelpMarker("Frame Generation (FSR3-MFG via DLSS Enabler)",
                                    "DLSS Enabler as dlss-enabler-headless.dll");

            if (!state.artursFgFileAvailable)
            {
                ImGui::TextColored(StatusError(), "Please put dlss-enabler-headless.dll into OptiScaler folder");
            }

            ImGui::TextColored(StatusWarn(), "Using a subset of features from DLSS Enabler");
        }
        else if (activeNvngxFg == FGNvngxReplacement::FFX)
        {
            SeparatorWithHelpMarker("Frame Generation (FSRFG via FFX)", "FFX using the DLSSG swapchain");
        }
        else if (activeNvngxFg == FGNvngxReplacement::Custom)
        {
            SeparatorWithHelpMarker(StrFmt("Frame Generation (%s)", state.activeFgNvngxCustom.c_str()).c_str(),
                                    "Custom DLSSG from the custom folder");
        }
        else if (activeNvngxFg == FGNvngxReplacement::Combo)
        {
            SeparatorWithHelpMarker("Frame Generation (Enabler + FFX)",
                                    "FFX for middle fake frames, and Enabler for the rest\n\n2x - FFX\n"
                                    "3x - Enabler\n4x - FFX + Enabler\n5x - Enabler\n6x - FFX + Enabler");
        }

        if (state.activeFgInput == FGInput::NvngxFG)
        {

            bool dmfgActive = state.dlssgGameDMFGSupported && config->FGDLSSGOverrideForceDMFG.value_or_default();

            if (!ReflexHooks::isReflexHooked())
            {
                ImGui::TextColored(StatusError(), "Reflex not hooked");
                ImGui::Text("If you are using an AMD/Intel GPU, then make sure you have Fakenvapi");
            }
            else if (ReflexHooks::dlssgFrameCountToGenerate() == 0 && !dmfgActive)
            {
                ImGui::Text("Please select DLSS Frame Generation in the game options\n"
                            "You might need to select DLSS first");
            }

            if (state.swapchainApi == DX12)
            {
                ImGui::Text("Current DLSSG state:");
                ImGui::SameLine();
                if (auto count = state.dlssgDetectedInterpolationCount; count > 0)
                {
                    ImGui::TextColored(toneMapColor(ImVec4(0.f, 1.f, 0.25f, 1.f)),
                                       std::format("ON {}x", count + 1).c_str());
                }
                else
                {
                    ImGui::TextColored(StatusError(), "OFF");
                }

                // Issue mostly shows up on AMD on Windows on pre-RDNA3 in some non-UE games
                // Hide to reduce confusion, config is still read
                const bool isUnrealEngine = State::Instance().NVNGX_Engine == NVSDK_NGX_ENGINE_TYPE_UNREAL ||
                                            State::Instance().gameQuirks & GameQuirk::ForceUnrealEngine;
                const bool isDllProxyNvngxType = activeNvngxFg == FGNvngxReplacement::Nukems ||
                                                 activeNvngxFg == FGNvngxReplacement::Arturs ||
                                                 activeNvngxFg == FGNvngxReplacement::Custom;
                if (isDllProxyNvngxType && !primaryGpu.dlssCapable && primaryGpu.fsr4Support == FSR4Support::None &&
                    !primaryGpu.d3d12IsVkd3dProton && !isUnrealEngine)
                {
                    if (bool makeDepthCopy = config->NvngxFGMakeDepthCopy.value_or_default();
                        ImGui::Checkbox("Fix broken visuals", &makeDepthCopy))
                    {
                        config->NvngxFGMakeDepthCopy = makeDepthCopy;
                    }
                    ShowTooltip("Makes a copy of the depth buffer\nCan fix broken visuals in some games on AMD "
                                "GPUs under Windows\nCan cause stutters, so best to use only when necessary");
                }
            }
        }

        bool isLoaded = false;
        if (state.swapchainApi == Vulkan)
            isLoaded = Nvngx_FG::isVulkanAvailable();
        if (state.swapchainApi == DX12)
            isLoaded = Nvngx_FG::isDx12Available();

        if (isLoaded)
        {
            // DLSS Enabler's own, or any custom provider reporting its antighosting version
            if (Nvngx_FG::supportsDispatchFlags())
            {
                auto antighostingVer = Nvngx_FG::extraVersion();

                if (activeNvngxFg == FGNvngxReplacement::Arturs || activeNvngxFg == FGNvngxReplacement::Combo)
                {
                    auto featureVer = Nvngx_FG::version();
                    ImGui::Text("DE Ver: %d.%d.%d.%d   GB Ver: %d.%d", featureVer.major, featureVer.minor,
                                featureVer.patch, featureVer.reserved, antighostingVer.major, antighostingVer.minor);
                }
                else
                {
                    ImGui::Text("GB Ver: %d.%d", antighostingVer.major, antighostingVer.minor);
                }

                static std::vector<FlagDefinition> common_flags = {
                    { "Antighosting (GB)", 0x00100000, "Enable anti-ghosting correction" },
                    { "Temporal HUD pin", 0x04000000, "Enable temporal HUD pinning (present-backbuffer stability)" }
                };

                static std::vector<FlagDefinition> uncommon_flags = {
                    //{ "Hudless UI mask", 0x02000000, "Use HUD-less as UI mask (DL2 inverted semantics)" },
                    { "HUD interpolation", 0x08000000, "HUD OF interpolation (0=legacy pin-present, 1=OF warp)" },
                    { "Ignore UI texture", 0x10000000, "Ignore dedicated DLSSG.UI texture (force legacy HUD path)" },
                    //{ "Dp4a active", 0x20000000, "OF pipeline using dp4a-accelerated SSD (SM 6.4+)" },
                    { "Pin backbuffer", 0x40000000, "Pin DLSSG.Backbuffer to subframe-1 snapshot across MFG frame" }
                };

                static std::vector<FlagDefinition> debug_flags = {
                    { "Antighosting red tint", 0x00200000, "Debug: red tint on corrected pixels" },
                    { "Antighosting split screen", 0x00400000, "Debug: split screen comparison" },
                    { "Frame index line", 0x00010000, "" },
                    { "HUD detection", 0x00020000, "" },
                    { "Disocclusion tint", 0x00040000, "" },
                    { "Artifacts detection", 0x00080000, "" },
                    { "Camera MV debug", 0x00800000, "Debug: blue tint where camera MV fallback is used" },
                    { "Generic visualization", 0x01000000, "Debug: trapezoid zone visualization" }
                };

                uint32_t temp_flags = config->NvngxFGDispatchFlags.value_or_default();
                bool changed = false;

                ImGui::Text("Raw DispatchFlags:");
                changed |= ImGui::InputScalar("##RawFlags", ImGuiDataType_U32, &temp_flags, NULL, NULL, "%08X",
                                              ImGuiInputTextFlags_CharsHexadecimal);

                ImGui::SameLine(0.0f, 20.0f * menuResScale);
                if (bool showDebug = config->NvngxFGShowDebug.value_or_default();
                    ImGui::Checkbox("Show Debug", &showDebug))
                {
                    config->NvngxFGShowDebug = showDebug;
                }
                ShowTooltip("Required for Debug flags to work correctly");

                ImGui::Spacing();

                if (auto ch = ScopedCollapsingHeader("Active DispatchFlags"); ch.IsHeaderOpen())
                {
                    ScopedIndent indent {};

                    auto render_flags = [&](const std::vector<FlagDefinition>& flags)
                    {
                        for (const auto& flag : flags)
                        {
                            changed |= ImGui::CheckboxFlags(flag.name.c_str(), &temp_flags, flag.mask);

                            if (ImGui::IsItemHovered() && !flag.description.empty())
                            {
                                ImGui::SetTooltip("%s", flag.description.c_str());
                            }
                        }
                    };

                    ImGui::TextDisabled("Common");
                    render_flags(common_flags);

                    ImGui::Spacing();
                    ImGui::TextDisabled("Uncommon");
                    render_flags(uncommon_flags);

                    if (config->NvngxFGShowDebug.value_or_default())
                    {
                        ImGui::Spacing();
                        ImGui::TextDisabled("Debug");
                        render_flags(debug_flags);
                    }
                }

                if (changed)
                {
                    config->NvngxFGDispatchFlags = temp_flags;
                }
            }

            if (activeNvngxFg == FGNvngxReplacement::Nukems)
            {
                if (ImGui::Checkbox("Enable Debug View", &state.dlssgDebugView))
                {
                    Nvngx_FG::setDebugView(state.dlssgDebugView);
                }
                if (ImGui::Checkbox("Interpolated frames only", &state.dlssgInterpolatedOnly))
                {
                    Nvngx_FG::setInterpolatedOnly(state.dlssgInterpolatedOnly);
                }
            }

            if (activeNvngxFg == FGNvngxReplacement::FFX || activeNvngxFg == FGNvngxReplacement::Combo)
            {
                if (_ffxFGIndex < 0 || _ffxFGIndex >= (int) state.ffxFGVersionNames.size())
                    _ffxFGIndex = config->FfxFGIndex.value_or_default();

                if (state.ffxFGVersionNames.size() > 0)
                {
                    ImGui::PushItemWidth(135.0f * menuResScale);

                    auto currentName = StrFmt("FSR %s", state.ffxFGVersionNames[_ffxFGIndex]);
                    if (ImGui::BeginCombo("FFX FG", currentName.c_str()))
                    {
                        for (int n = 0; n < state.ffxFGVersionIds.size(); n++)
                        {
                            auto name = StrFmt("FSR %s", state.ffxFGVersionNames[n]);
                            if (ImGui::Selectable(name.c_str(), config->FfxFGIndex.value_or_default() == n))
                                _ffxFGIndex = n;
                        }

                        ImGui::EndCombo();
                    }
                    ImGui::PopItemWidth();

                    ShowTooltip("List of FGs reported by FFX SDK");

                    ImGui::SameLine(0.0f, 6.0f);

                    if (ImGui::Button("Change FG") && _ffxFGIndex != config->FfxFGIndex.value_or_default())
                    {
                        config->FfxFGIndex = _ffxFGIndex;
                        state.fgChanged = true;
                    }
                }

                bool fgAsync = config->FGAsync.value_or_default();
                if (ImGui::Checkbox("Allow Async##2", &fgAsync))
                {
                    config->FGAsync = fgAsync;

                    if (config->IsFGEnabled())
                    {
                        state.fgChanged = true;
                        LOG_DEBUG("Async set FGChanged");
                    }
                }
                ShowTooltip("Enable Async for better FG performance\nMight cause crashes, especially with HUD Fix!");

                ImGui::SameLine(0.0f, 20.0f * menuResScale);
                bool fgDV = config->FGDebugView.value_or_default();
                if (ImGui::Checkbox("Debug View##3", &fgDV))
                {
                    config->FGDebugView = fgDV;

                    if (config->IsFGEnabled())
                    {
                        state.fgChanged = true;
                        LOG_DEBUG("DebugView set FGChanged");
                    }
                }
                ShowTooltip("Enable FSR3.1-FG Debug view\n\n"
                            "Top left: Game Motion Vectors\n"
                            "Top middle: GMV Depth\n"
                            "Top right: Optical Flow MV\n"
                            "Middle: Interpolated frame only\n"
                            "Bottom left: Disocclusion mask\n"
                            "Bottom middle: Interpolation source (w/o UI)\n"
                            "Bottom right: HUDless resource");

                if (Nvngx_FG::version().major > 3)
                {
                    ImGui::SameLine(0.0f, 20.0f * menuResScale);
                    if (bool fgwm = config->FSRFGEnableWatermark.value_or_default();
                        ImGui::Checkbox("Enable Watermark", &fgwm))
                    {
                        LOG_DEBUG("FSRFGEnableWatermark set FGWatermark: {}", fgwm);
                        config->FSRFGEnableWatermark = fgwm;
                        Util::SetFlagEnvVar(L"MLFI-WATERMARK", fgwm);

                        // The driver reads the variable on context creation
                        if (config->IsFGEnabled())
                            state.fgChanged = true;
                    }
                }
            }

            if (bool disableHudless = config->NvngxFGDisableHudless.value_or_default();
                ImGui::Checkbox("Disable HUDless", &disableHudless))
            {
                config->NvngxFGDisableHudless = disableHudless;
            }
            ShowTooltip("Might be required for some sets of DispatchFlags");
        }
    }

    // FSR-FG Inputs
    if (ScopedCard::Shows("fg_fsrfg_inputs") && state.currentFGSwapchain != nullptr &&
        (state.activeFgInput == FGInput::FSRFG || state.activeFgInput == FGInput::FSRFG30))
    {
        ScopedCard card;

        SeparatorWithHelpMarker("Frame Generation (FSR-FG Inputs)", "Select FSR-FG in-game");

        auto fgOutput = reinterpret_cast<IFGFeature_Dx12*>(state.currentFG);
        if (fgOutput != nullptr)
        {
            ImGui::Text("Current FSR-FG state:");
            ImGui::SameLine();
            if (state.fsrfgInputActive)
            {
                if (fgOutput->IsActive())
                    ImGui::TextColored(toneMapColor(ImVec4(0.f, 1.f, 0.25f, 1.f)), "ON");
                else
                    ImGui::TextColored(toneMapColor(ImVec4(1.0f, 0.647f, 0.0f, 1.f)), "ACTIVATE FG");
            }
            else
            {
                ImGui::TextColored(StatusError(), "OFF");
                ImGui::Text("Please select FSR Frame Generation in the game options\n"
                            "You might need to select FSR first");
            }
        }

        bool skipConfig = config->FSRFGSkipConfigForHudless.value_or_default();
        if (ImGui::Checkbox("Skip Config for HUDless", &skipConfig))
            config->FSRFGSkipConfigForHudless = skipConfig;

        ShowTooltip("Do not use HUDless set at ffxConfig");

        ImGui::SameLine(0.0f, 6.0f);

        bool skipDispatch = config->FSRFGSkipDispatchForHudless.value_or_default();
        if (ImGui::Checkbox("Skip Dispatch for HUDless", &skipDispatch))
            config->FSRFGSkipDispatchForHudless = skipDispatch;

        ShowTooltip("Do not use HUDless set at ffxDispatch");
    }

    // Streamline FG Inputs
    if (ScopedCard::Shows("fg_sl_inputs") && state.currentFGSwapchain != nullptr &&
        state.activeFgInput == FGInput::DLSSG)
    {
        ScopedCard card;

        SeparatorWithHelpMarker("Frame Generation (Streamline FG Inputs)", "Select DLSS-FG in-game");

        auto fgOutput = reinterpret_cast<IFGFeature_Dx12*>(state.currentFG);

        if (!ReflexHooks::isReflexHooked())
        {
            ImGui::TextColored(StatusError(), "Reflex not hooked");
            ImGui::Text("If you are using an AMD/Intel GPU, then make sure you have fakenvapi");
        }
        else if (fgOutput != nullptr)
        {
            ImGui::Text("Current Streamline FG state:");
            ImGui::SameLine();
            if ((state.fgLastFrame - state.dlssgLastFrame) < 3)
            {
                if (fgOutput->IsActive())
                    ImGui::TextColored(toneMapColor(ImVec4(0.f, 1.f, 0.25f, 1.f)), "ON");
                else
                    ImGui::TextColored(toneMapColor(ImVec4(1.0f, 0.647f, 0.0f, 1.f)), "ACTIVATE FG");
            }
            else
            {
                ImGui::TextColored(StatusError(), "OFF");
                ImGui::Text("Please select DLSS Frame Generation in the game options\n"
                            "You might need to select DLSS first");
            }
        }
    }
}

void MenuCommon::RenderFsrCommonSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;

    if (currentFeature != nullptr && !currentFeature->IsFrozen())
    {
        // FSR Common -----------------
        if (currentFeature != nullptr && !currentFeature->IsFrozen() &&
            (state.activeFgOutput == FGOutput::FSRFG || IsFsr(currentBackend)))
        {
            SeparatorWithHelpMarker("FSR Common Settings", "Affects both FSR-FG & Upscalers");

            bool useFsrVales = config->FsrUseFsrInputValues.value_or_default();
            if (ImGui::Checkbox("Use FSR Input Values", &useFsrVales))
                config->FsrUseFsrInputValues = useFsrVales;

            ImGui::Spacing();
            if (auto ch = ScopedCollapsingHeader("FoV & Camera Values"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};
                ImGui::Spacing();

                bool useVFov = config->FsrVerticalFov.has_value() || !config->FsrHorizontalFov.has_value();

                float vfov = config->FsrVerticalFov.value_or_default();
                float hfov = config->FsrHorizontalFov.value_or(90.0f);

                if (useVFov && !config->FsrVerticalFov.has_value())
                    config->FsrVerticalFov = vfov;
                else if (!useVFov && !config->FsrHorizontalFov.has_value())
                    config->FsrHorizontalFov = hfov;

                if (ImGui::RadioButton("Use Vert. Fov", useVFov))
                {
                    config->FsrHorizontalFov.reset();
                    config->FsrVerticalFov = vfov;
                    useVFov = true;
                }

                ImGui::SameLine(0.0f, 6.0f);

                if (ImGui::RadioButton("Use Horz. Fov", !useVFov))
                {
                    config->FsrVerticalFov.reset();
                    config->FsrHorizontalFov = hfov;
                    useVFov = false;
                }

                if (useVFov)
                {
                    if (ImGui::SliderFloat("Vert. FOV", &vfov, 0.0f, 180.0f, "%.1f"))
                        config->FsrVerticalFov = vfov;

                    ShowTooltip("Might help achieve better image quality");
                }
                else
                {
                    if (ImGui::SliderFloat("Horz. FOV", &hfov, 0.0f, 180.0f, "%.1f"))
                        config->FsrHorizontalFov = hfov;

                    ShowTooltip("Might help achieve better image quality");
                }

                float cameraNear;
                float cameraFar;

                cameraNear = config->FsrCameraNear.value_or_default();
                cameraFar = config->FsrCameraFar.value_or_default();

                if (ImGui::SliderFloat("Camera Near", &cameraNear, 0.1f, 500000.0f, "%.1f"))
                    config->FsrCameraNear = cameraNear;
                ShowTooltip("Might help achieve better image quality\n"
                            "And potentially less ghosting");

                if (ImGui::SliderFloat("Camera Far", &cameraFar, 0.1f, 500000.0f, "%.1f"))
                    config->FsrCameraFar = cameraFar;
                ShowTooltip("Might help achieve better image quality\n"
                            "And potentially less ghosting");

                if (ImGui::Button("Reset Camera Values"))
                {
                    config->FsrVerticalFov.reset();
                    config->FsrHorizontalFov.reset();
                    config->FsrCameraNear.reset();
                    config->FsrCameraFar.reset();
                }

                ImGui::SameLine(0.0f, 6.0f);
                ImGui::Text("Near: %.1f Far: %.1f",
                            state.lastFsrCameraNear < 500000.0f ? state.lastFsrCameraNear : 500000.0f,
                            state.lastFsrCameraFar < 500000.0f ? state.lastFsrCameraFar : 500000.0f);

                ImGui::Spacing();
                ImGui::Spacing();
            }
        }
    }
}

void MenuCommon::RenderFramerateSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& menuResScale = ctx.menuResScale;

    // Framerate ---------------------
    if (state.reflexLimitsFps || config->OverlayMenu.value_or_default())
    {
        SeparatorWithHelpMarker(
            "Framerate", "Uses Reflex when possible\nOn AMD/Intel cards, you can use Fakenvapi to substitute Reflex");

        static std::string currentMethod {};
        const LowLatencyMode activeOutput = InputCommon::active_output();

        // The Reflex output limits through the driver's Reflex
        if (state.reflexLimitsFps)
        {
            currentMethod = "Reflex";
        }
        else if (InputCommon::can_limit_fps())
        {
            // The game's XeFG with its own XeLL
            if (InputXeLL::IsNative())
                currentMethod = "Game's XeLL";
            else if (activeOutput == LowLatencyMode::AntiLag2)
                currentMethod = "FSR Anti-Lag 2.0";
            else if (activeOutput == LowLatencyMode::LatencyFlex)
                currentMethod = "LatencyFlex";
            else if (activeOutput == LowLatencyMode::AntiLagVk)
                currentMethod = "Vulkan AntiLag";
            else if (activeOutput == LowLatencyMode::Reflex)
                currentMethod = "Reflex";
            else if (activeOutput == LowLatencyMode::FpsLimiter)
                currentMethod = "FPS Limiter";
            else if (activeOutput == LowLatencyMode::LatencyFlex2)
                currentMethod = "LatencyFleX 2";
            else
                currentMethod = "XeLL";
        }
        else
        {
            switch (FrameLimit::currentMode())
            {
            case FrameLimit::Mode::FrontEdgeJit:
                currentMethod = "Front-Edge JIT";
                break;
            case FrameLimit::Mode::FrontEdgeSync:
                currentMethod = "Front-Edge Sync";
                break;
            case FrameLimit::Mode::BackEdge:
                currentMethod = "Back-Edge";
                break;
            }
        }

        const auto syncStats = FrameLimit::getStats();
        if (syncStats.simStartActive)
            currentMethod.append(syncStats.earlyAcquireActive ? " + EarlyAcquire" : " + Waitable");
        if (syncStats.gpuSyncActive)
            currentMethod.append(syncStats.gpuSyncStrict ? " + GPU SyncFlush" : " + GPU Queue<=1");
        if (syncStats.fgSubframePacingActive && syncStats.fgSubframeMultiplier > 0)
        {
            currentMethod.append(syncStats.fgSubframeHwScheduled
                                     ? std::format(" + FG {}x VirtualVSync [HW]", syncStats.fgSubframeMultiplier)
                                     : std::format(" + FG {}x VirtualVSync", syncStats.fgSubframeMultiplier));
        }
        if (syncStats.vblankLocked && syncStats.detectedRefreshHz > 0.0)
            currentMethod.append(std::format(" + VBlank PLL ({:.1f} Hz)", syncStats.detectedRefreshHz));
        if (syncStats.gamescopeLimiterDetected)
            currentMethod.append(" [Gamescope]");
        if (syncStats.externalLimiterDetected)
            currentMethod.append(" [Ext Limiter]");
        if (syncStats.priorityBoostActive)
            currentMethod.append(" [RT]");

        if (state.rtssReflexInjection)
            currentMethod.append(" (RTSS)");

        ImGui::Text("Current method: %s", currentMethod.c_str());

        if (syncStats.displayTimingActive || syncStats.presentTimingExtActive || syncStats.presentWaitActive ||
            syncStats.vblankLocked || syncStats.gpuSyncActive || syncStats.fgSubframePacingActive ||
            syncStats.lastCpuWorkUs > 0 || syncStats.lastGpuWorkUs > 0)
        {
            const std::string marginText =
                syncStats.lastPresentMarginUs > 0
                    ? std::format(" | Margin: {:.2f} ms", syncStats.lastPresentMarginUs / 1000.0)
                    : "";
            const std::string inFlightText =
                syncStats.activeMaxInFlight > 0 ? std::format(" | InFlight: {}", syncStats.activeMaxInFlight) : "";
            const std::string calText = syncStats.calibratedTimestampsActive ? " [Cal]" : "";
            const char* syncSource =
                syncStats.fgSubframeHwScheduled
                    ? "VirtualVSync (HW Scheduled)"
                    : (syncStats.displayTimingScheduleActive
                           ? (syncStats.presentTimingExtActive ? "PresentTiming (Scheduled)"
                                                               : "DisplayTiming (Scheduled)")
                           : (syncStats.presentTimingExtActive ? "PresentTiming [EXT]"
                              : syncStats.displayTimingActive  ? "DisplayTiming"
                              : syncStats.presentWaitActive    ? "PresentWait"
                              : syncStats.gpuSyncActive        ? (syncStats.gpuSyncStrict ? "GPU SyncFlush" : "GPU Queue<=1")
                                                               : "DXGI Sync"));
            const std::string gpuText =
                syncStats.lastGpuJitterUs > 0
                    ? std::format("{:.2f} (+-{:.2f}) ms", syncStats.lastGpuWorkUs / 1000.0,
                                  syncStats.lastGpuJitterUs / 1000.0)
                    : std::format("{:.2f} ms", syncStats.lastGpuWorkUs / 1000.0);
            const std::string jitterText =
                syncStats.lastPacingJitterUs > 0
                    ? (syncStats.lastPacingWorstSpikeUs > 0
                           ? std::format(" | Jitter: {:.2f} ms (max {:.2f})", syncStats.lastPacingJitterUs / 1000.0,
                                         syncStats.lastPacingWorstSpikeUs / 1000.0)
                           : std::format(" | Jitter: {:.2f} ms", syncStats.lastPacingJitterUs / 1000.0))
                    : "";
            ImGui::Text("Sync: %s%s%s%s%s%s | CPU: %.2f ms | GPU: %s | Slack: %llu us", syncSource, calText.c_str(),
                        syncStats.vblankLocked ? " (Locked)" : " (Async/VRR)", marginText.c_str(),
                        inFlightText.c_str(), jitterText.c_str(), syncStats.lastCpuWorkUs / 1000.0, gpuText.c_str(),
                        static_cast<unsigned long long>(syncStats.lastTimerOvershootUs));
        }

        if (syncStats.externalLimiterDetected)
        {
            ImGui::TextColored(StatusWarn(),
                               "External limiter detected (DXVK_FRAME_RATE / MANGOHUD); unset it to avoid double pacing");
        }

        if (FrameLimit::targetFps() > 0.0f || syncStats.fgSubframePacingActive)
        {
            float pacerHistory[120] {};
            int count = 0;
            float minMs = 0.0f;
            float maxMs = 0.0f;
            FrameLimit::getRecentFrameTimes(pacerHistory, 120, count, minMs, maxMs);
            if (count > 2)
            {
                const float pad = std::max(0.25f, (maxMs - minMs) * 0.15f);
                const std::string overlay = std::format("{:.2f} - {:.2f} ms", minMs, maxMs);
                ImGui::PlotLines("##PacerFrametime", pacerHistory, count, 0, overlay.c_str(),
                                 std::max(0.0f, minMs - pad), maxMs + pad, ImVec2(0.0f, 38.0f * menuResScale));
            }
        }

        if (activeOutput == LowLatencyMode::AntiLag2)
            ShowTooltip("FSR Anti-Lag 2.0 is the new name for AntiLag 2\nDon't ask me why");

        if (state.reflexShowWarning)
        {
            ImGui::TextColored(StatusError(), "Using Reflex's limit with FSR FG has performance overhead");

            ImGui::Spacing();
        }

        // set initial value
        if (std::isinf(_limitFps))
            _limitFps = config->FramerateLimit.value_or_default();

        float fpsSliderMax = (float) std::max(200, refreshRate);
        ImGui::SliderFloat("FPS Limit", &_limitFps, 0, fpsSliderMax, "%.0f");

        if (ImGui::Button("Apply Limit"))
        {
            config->FramerateLimit = _limitFps;
        }

        ImGui::SameLine(0.0f, 16.0f);

        if (ImGui::Button("Reset Limit"))
        {
            _limitFps = 0.0f;
            config->FramerateLimit = _limitFps;
        }

        {
            const char* modeItems[] = { "Front-Edge JIT (Low Latency)", "Front-Edge Sync (Pre-Present)",
                                        "Back-Edge (Post-Present)" };
            int limitMode = std::clamp(config->FramerateLimitMode.value_or_default(), 0, 2);
            if (ImGui::Combo("Pacing Mode", &limitMode, modeItems, IM_ARRAYSIZE(modeItems)))
                config->FramerateLimitMode = limitMode;
            GnuUi::HelpWithLiveAdvice(
                "Front-Edge JIT: Sleeps after present minus CPU work, then trims pre-present (Recommended).\n"
                "Front-Edge Sync: Waits right before Present aligned to VBlank.\n"
                "Back-Edge: Simple post-present sleep.",
                [&]() -> std::string
                {
                    const float jitterMs = static_cast<float>(syncStats.lastPacingJitterUs) / 1000.0f;
                    if (jitterMs > 1.2f)
                        return std::format("Live output: Pacing jitter {:.2f} ms. Try Front-Edge Sync (mode 1) for tighter frame times.",
                                             jitterMs);
                    return std::format("Live output: CPU {:.2f} ms | GPU {:.2f} ms | Jitter {:.2f} ms{}.",
                                       static_cast<float>(syncStats.lastCpuWorkUs) / 1000.0f,
                                       static_cast<float>(syncStats.lastGpuWorkUs) / 1000.0f, jitterMs,
                                       syncStats.vblankLocked ? " (VBlank locked)" : "");
                },
                "Framerate.LimitMode");

            const char* inFlightItems[] = { "Off", "Auto (Adaptive)", "1 (Strict)", "2 (Balanced)", "3", "4" };
            const int inFlightValues[] = { -1, 0, 1, 2, 3, 4 };
            int rawInFlight = config->FramerateLimitMaxInFlight.value_or_default();
            int inFlightIdx = 1;
            for (int i = 0; i < IM_ARRAYSIZE(inFlightValues); ++i)
            {
                if (inFlightValues[i] == rawInFlight)
                {
                    inFlightIdx = i;
                    break;
                }
            }
            if (ImGui::Combo("Max In-Flight Presents", &inFlightIdx, inFlightItems, IM_ARRAYSIZE(inFlightItems)))
                config->FramerateLimitMaxInFlight = inFlightValues[inFlightIdx];
            GnuUi::HelpWithLiveAdvice(
                "Bounds swapchain queue buildup using VK_KHR_present_wait / waitable frame latency (recommended: Auto).",
                [&]() -> std::string
                {
                    const auto fs = FrameStats::Compute();
                    if (rawInFlight == -1)
                        return "Live output: Off. Set to Auto (0) or 1-2 to eliminate swapchain buffering lag.";
                    if (fs.samples >= 30 && syncStats.activeMaxInFlight == 1 && fs.low1Fps < fs.avgFps * 0.70f)
                        return std::format("Live output: Active depth 1 (1% low {:.1f} vs avg {:.1f} FPS). Raise to 2 if throughput drops.",
                                             fs.low1Fps, fs.avgFps);
                    return std::format("Live output: Bounding {} in-flight presents (GPU {:.2f} ms). Lower to 1 for min lag; 2-3 if GPU-bound.",
                                       syncStats.activeMaxInFlight, static_cast<float>(syncStats.lastGpuWorkUs) / 1000.0f);
                },
                "Framerate.MaxInFlight");

            float syncMargin = config->FramerateLimitSyncMarginMs.value_or_default();
            if (ImGui::SliderFloat("VBlank Margin (ms)", &syncMargin, 0.0f, 3.0f, "%.2f"))
                config->FramerateLimitSyncMarginMs = syncMargin;
            ShowTooltip("Lead time ahead of detected VBlank edge when VBlank phase lock is active");

            bool dtSchedule = config->FramerateLimitDisplayTimingSchedule.value_or_default();
            if (ImGui::Checkbox("Compositor DesiredPresentTime", &dtSchedule))
                config->FramerateLimitDisplayTimingSchedule = dtSchedule;
            ShowTooltip("Schedules VK_GOOGLE_display_timing / VK_EXT_present_timing target time when calibrated");

            bool priorityBoost = config->FramerateLimitPriorityBoost.value_or_default();
            if (ImGui::Checkbox("Pacing Thread Priority Boost", &priorityBoost))
                config->FramerateLimitPriorityBoost = priorityBoost;
            ShowTooltip("Elevates presenting/pacing thread priority (MMCSS Games + Highest) while limiting FPS\n"
                        "to reduce OS wakeup jitter on Proton/Linux (rtkit/gamemode) and Windows");

            const char* gpuSyncItems[] = { "Off", "Auto (Adaptive)", "Strict (SyncFlush)" };
            int gpuSyncMode = std::clamp(config->FramerateLimitGpuSync.value_or_default(), 0, 2);
            if (ImGui::Combo("GPU Sync", &gpuSyncMode, gpuSyncItems, IM_ARRAYSIZE(gpuSyncItems)))
                config->FramerateLimitGpuSync = gpuSyncMode;
            GnuUi::HelpWithLiveAdvice(
                "Synchronizes GPU completion before Present across D3D12, D3D11, and Vulkan (recommended: Auto).",
                [&]() -> std::string
                {
                    if (gpuSyncMode == 0)
                        return "Live output: Off. Use Auto (1) to cap GPU queue lag even alongside Reflex/AntiLag.";
                    return std::format("Live output: {} (GPU {:.2f} ms, jitter {:.2f} ms). Use Strict (2) if GPU-bound input lag persists; Auto (1) for best FPS.",
                                       syncStats.gpuSyncStrict ? "Depth-0 SyncFlush" : "Depth-1 Bounded",
                                       static_cast<float>(syncStats.lastGpuWorkUs) / 1000.0f,
                                       static_cast<float>(syncStats.lastGpuJitterUs) / 1000.0f);
                },
                "Framerate.GpuSync");

            const char* subframeItems[] = { "Off", "Virtual VSync 3x+ (Default)", "Virtual VSync 2x+" };
            int subframeMode = std::clamp(config->FramerateLimitFgSubframeMode.value_or_default(), 0, 2);
            if (ImGui::Combo("FG Virtual VSync", &subframeMode, subframeItems, IM_ARRAYSIZE(subframeItems)))
                config->FramerateLimitFgSubframeMode = subframeMode;
            GnuUi::HelpWithLiveAdvice(
                "Closed-loop / hardware-scheduled subframe pacing for FG outputs across capped and uncapped VRR.\n"
                "Mode 2 (2x+) avoids double-pacing backends that already pace 2x output (FSR-FG / Windows DLSS-G).",
                [&]() -> std::string
                {
                    if (subframeMode == 0)
                        return "Live output: Off. Enable 3x+ (1) or 2x+ (2) if generated frames burst back-to-back.";
                    return syncStats.fgSubframePacingActive
                               ? std::format("Live output: Active ({}x FG, {}, {} jitter {:.2f} ms, worst {:.2f} ms).",
                                             syncStats.fgSubframeMultiplier,
                                             syncStats.fgSubframeHwScheduled ? "HW Scheduled" : "CPU Paced",
                                             syncStats.fgSubframeScanoutMeasured ? "scanout" : "present",
                                             static_cast<float>(syncStats.lastPacingJitterUs) / 1000.0f,
                                             static_cast<float>(syncStats.lastPacingWorstSpikeUs) / 1000.0f)
                               : "Live output: Armed (waiting for multi-frame FG output presents). Use mode 2 to include 2x FG.";
                },
                "Framerate.FgSubframeMode");
        }

        ImGui::Spacing();
        if (auto ch = ScopedCollapsingHeader("VRR Frame Cap Calculator"); ch.IsHeaderOpen())
        {
            ScopedIndent indent {};
            ImGui::Spacing();

            ImGui::PushItemWidth(105.0f * menuResScale);
            ImGui::InputInt("Refresh Rate", &refreshRate, 1, 1, ImGuiInputTextFlags_None);
            ImGui::PopItemWidth();

            float refreshRateF = static_cast<float>(refreshRate);
            constexpr float margin = 0.3f; // in ms
            float frameCap = std::round(10000.f / (1000.f / refreshRateF + margin)) / 10.f;

            ImGui::Text("Calculated Cap: %.1f", frameCap);

            ImGui::SameLine(0.0f, 16.0f);

            if (ImGui::Button("Set as FPS Limit"))
            {
                _limitFps = frameCap;
                config->FramerateLimit = _limitFps;
            }
        }
    }
}

template <typename T> std::string GetMenuOptionLabel(const std::vector<MenuOption<T>>& options, T targetValue)
{
    auto it = std::find_if(options.begin(), options.end(),
                           [targetValue](const MenuOption<T>& option) { return option.value == targetValue; });

    if (it != options.end())
    {
        return it->label;
    }

    return "Unknown";
}

void MenuCommon::RenderLowLatencySettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;

    // Low Latency ---------------------------
    SectionTitle("Low Latency");

    static std::vector<MenuOption<LowLatencyInput>> lowLatencyInput = {
        { LowLatencyInput::None, "None" },
        { LowLatencyInput::Auto, "Default" },
        { LowLatencyInput::AntiLag2, "FSR Anti-Lag 2.0" },
        { LowLatencyInput::Reflex, "Reflex" },
        { LowLatencyInput::XeLL, "XeLL" },
        { LowLatencyInput::UeLowLatency, "UeLowLatency" },
        { LowLatencyInput::OptiScaler, "OptiScaler" },
    };

    static std::vector<MenuOption<LowLatencyMode>> lowLatencyOutput = {
        { LowLatencyMode::None, "None" },
        { LowLatencyMode::Auto, "Auto" },
        { LowLatencyMode::LatencyFlex, "LatencyFlex" },
        { LowLatencyMode::AntiLag2, "FSR Anti-Lag 2.0" },
        { LowLatencyMode::XeLL, "XeLL" },
        { LowLatencyMode::AntiLagVk, "AntiLag Vk" },
        { LowLatencyMode::Reflex, "Reflex" },
        { LowLatencyMode::FpsLimiter, "FPS Limiter", "Only limits the FPS" },
        { LowLatencyMode::LatencyFlex2, "LatencyFleX 2", "D3D12, D3D11 on DXVK, and Vulkan" },
    };

    LowLatencyInput activeInput {};
    LowLatencyMode activeOutput {};

    if (ImGui::BeginTable("lowLatencyActive", 2, ImGuiTableFlags_SizingStretchSame))
    {
        InputCommon::get_currently_active(activeInput, activeOutput);

        ImGui::TableNextColumn();

        ImGui::Text("Active input: %s", GetMenuOptionLabel(lowLatencyInput, activeInput).c_str());

        ImGui::TableNextColumn();

        ImGui::Text("Active output: %s", GetMenuOptionLabel(lowLatencyOutput, activeOutput).c_str());

        ImGui::EndTable();
    }

    if (ImGui::BeginTable("lowLatencySelection", 2, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();

        auto avalibleInputs = InputCommon::get_avaliable_inputs();

        // Inputs become available as the game starts sending them
        for (auto type : { LowLatencyInput::AntiLag2, LowLatencyInput::Reflex, LowLatencyInput::XeLL,
                           LowLatencyInput::UeLowLatency })
        {
            auto& option = lowLatencyInput[(uint32_t) type];
            option.disabled = !avalibleInputs[type];
            option.tooltip = option.disabled ? "The game doesn't send it" : "";
        }

        auto defaultInput = InputCommon::default_input();
        lowLatencyInput[(uint32_t) LowLatencyInput::None].set_hidden(true);

        // Only the default when the game has nothing of its own
        lowLatencyInput[(uint32_t) LowLatencyInput::OptiScaler].set_hidden(true);
        lowLatencyInput[(uint32_t) LowLatencyInput::Auto].label = "Auto";
        lowLatencyInput[(uint32_t) LowLatencyInput::Auto].tooltip =
            "The best input the game sends: Reflex, XeLL when enabled in the game, AntiLag 2, UE, XeLL.\n"
            "AntiLag 2 first while the game's FSR-FG reports its frames through it.\n"
            "Without any, OptiScaler's own with the DLSSG output.";

        auto forcedInput = InputCommon::forced_input();
        auto input = forcedInput.value_or(config->LowLatencyInput.value_or_default());

        if (input == LowLatencyInput::None)
            input = LowLatencyInput::Auto;

        auto selectedInput = input;

        ImGui::BeginDisabled(forcedInput.has_value());
        PopulateCombo("Input", selectedInput, lowLatencyInput);
        ImGui::EndDisabled();

        if (forcedInput.has_value() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Set by XeFG: the game's own keeps its XeLL");
        else if (selectedInput != input)
            config->LowLatencyInput = selectedInput;

        ImGui::TableNextColumn();

        lowLatencyOutput[(uint32_t) LowLatencyMode::None].set_hidden(true);

        // Each API has its own, the other API's selection maps to it. The API can change, so no sticky setters.
        const auto api = InputCommon::uses_api();
        const bool vulkan = api == API::Vulkan;
        const bool outputForced = InputCommon::forced_output().has_value();

        // OptiScaler's XeFG paces with XeLL on D3D12 (also for D3D11 games through interop), the GPU's Reflex or
        // AntiLag 2 output can sleep instead while XeFG keeps an XeLL context of its own
        const bool optiXefg = state.activeFgOutput == FGOutput::XeFG;

        lowLatencyOutput[(uint32_t) LowLatencyMode::AntiLag2].hidden = vulkan;
        lowLatencyOutput[(uint32_t) LowLatencyMode::XeLL].hidden =
            !outputForced && !optiXefg && (vulkan || api == API::DX11);
        lowLatencyOutput[(uint32_t) LowLatencyMode::AntiLagVk].hidden = !vulkan;

        auto disable = [](MenuOption<LowLatencyMode>& option, bool condition, const char* reason)
        {
            option.disabled = condition;
            option.tooltip = condition ? reason : "";
        };

        for (auto mode : { LowLatencyMode::Reflex, LowLatencyMode::AntiLag2, LowLatencyMode::AntiLagVk })
        {
            auto reason = InputCommon::output_unavailable(mode, api);
            disable(lowLatencyOutput[(uint32_t) mode], reason != nullptr, reason);
        }

        disable(lowLatencyOutput[(uint32_t) LowLatencyMode::LatencyFlex], optiXefg, "Not with XeFG");

        lowLatencyOutput[(uint32_t) LowLatencyMode::Auto].label = "Auto";
        lowLatencyOutput[(uint32_t) LowLatencyMode::Auto].tooltip =
            vulkan ? "The GPU's own: AntiLag on AMD, Reflex on Nvidia, LatencyFlex otherwise"
            : api == API::DX11
                ? "The GPU's own: AntiLag 2 on AMD, Reflex on Nvidia, LatencyFlex otherwise"
                : "The GPU's own: AntiLag 2 on AMD, Reflex on Nvidia, XeLL on Intel, LatencyFlex otherwise";

        if (optiXefg)
        {
            auto& autoTooltip = lowLatencyOutput[(uint32_t) LowLatencyMode::Auto].tooltip;
            autoTooltip = "XeLL, XeFG paces with it.";

            if (!lowLatencyOutput[(uint32_t) LowLatencyMode::Reflex].disabled)
                autoTooltip += "\nReflex can do the sleeping instead, XeFG keeps an XeLL context of its own.";
            else if (!lowLatencyOutput[(uint32_t) LowLatencyMode::AntiLag2].disabled)
                autoTooltip += "\nAntiLag 2 can do the sleeping instead, XeFG keeps an XeLL context of its own.";
        }

        // Frame generation decides the output it works with
        auto forcedOutput = InputCommon::forced_output();
        auto output = forcedOutput.value_or(config->LowLatencyOutput.value_or_default());

        // An output the GPU can't run works as Auto
        if (output == LowLatencyMode::None || InputCommon::output_unavailable(output, api))
            output = LowLatencyMode::Auto;

        // The other API's AntiLag
        if (vulkan && output == LowLatencyMode::AntiLag2)
            output = LowLatencyMode::AntiLagVk;
        else if (!vulkan && output == LowLatencyMode::AntiLagVk)
            output = LowLatencyMode::AntiLag2;

        // No XeLL on D3D11 unless OptiScaler's XeFG runs it on D3D12, Auto picks the GPU's own
        if (!forcedOutput.has_value() && !optiXefg && api == API::DX11 && output == LowLatencyMode::XeLL)
            output = LowLatencyMode::Auto;

        auto selectedOutput = output;

        ImGui::BeginDisabled(forcedOutput.has_value());
        PopulateCombo("Output", selectedOutput, lowLatencyOutput);
        ImGui::EndDisabled();

        if (forcedOutput.has_value() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Set by XeFG: the game's own keeps its XeLL (only the FPS limit is OptiScaler's)");
        else if (selectedOutput != output)
            config->LowLatencyOutput = selectedOutput;

        ImGui::EndTable();
    }

    if (InputCommon::xefg_output_change_pending())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, StatusWarn());
        ImGui::TextWrapped("Save Settings and restart the game: XeFG keeps the low latency output it started with");
        ImGui::PopStyleColor();
    }

    if (auto reason = InputCommon::incompatibility(activeInput, activeOutput))
    {
        ImGui::PushStyleColor(ImGuiCol_Text, StatusWarn());
        ImGui::TextWrapped("Incompatible: %s", reason);
        ImGui::PopStyleColor();
    }

    if (activeOutput == LowLatencyMode::LatencyFlex)
    {
        static const std::vector<MenuOption<LFXMode>> lfx_modes = {
            { LFXMode::Conservative, "Conservative", "The safest, but might not reduce latency well" },
            { LFXMode::Aggressive, "Aggressive",
              "Improves latency, but in some cases will lower FPS more than expected" },
            { LFXMode::ReflexIDs, "Reflex ID",
              "Best when can be used, some games are not compatible (e.g. Cyberpunk)\n"
              "and will fallback to Aggressive" }
        };

        PopulateCombo("LatencyFlex mode", config->FN_LatencyFlexMode, lfx_modes);
    }

    static std::vector<MenuOption<ForceReflex>> lowlatency_states = { { ForceReflex::InGame, "Follow in-game" },
                                                                      { ForceReflex::ForceDisable, "Force Disable" },
                                                                      { ForceReflex::ForceEnable, "Force Enable" } };

    ImGui::SetNextItemWidth(150.0f * ctx.menuResScale);
    PopulateCombo("Force State", config->FN_ForceReflex, lowlatency_states);
}

void MenuCommon::RenderActiveImageSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    bool rcasEnabled = false;

    // SHARPNESS -----------------------------
    SectionTitle("Sharpness");

    if (bool overrideSharpness = config->OverrideSharpness.value_or_default();
        ImGui::Checkbox("Override", &overrideSharpness))
    {
        config->OverrideSharpness = overrideSharpness;

        if ((currentBackend == Upscaler::DLSS || currentBackend == Upscaler::DLSS_on12) &&
            currentFeature != nullptr && currentFeature->Version().major < 3)
        {
            state.newBackend = currentBackend;
            MARK_ALL_BACKENDS_CHANGED();
        }
    }
    ShowTooltip("Ignores the value sent by the game\n"
                "and uses the value set below");

    ImGui::SameLine(0.0f, 16.0f * menuResScale);

    float featuresCurrentSharpness = currentFeature != nullptr ? currentFeature->Sharpness() : 0.0f;
    if (featuresCurrentSharpness > 0.0f)
        ImGui::TextDisabled("(Current: %.3f)", featuresCurrentSharpness);
    else
        ImGui::TextDisabled("(Current: disabled)");

    ImGui::BeginDisabled(!config->OverrideSharpness.value_or_default());

    float sharpness = config->Sharpness.value_or_default();

    if (ImGui::SliderFloat("Strength", &sharpness, 0.0f, 1.0f))
        config->Sharpness = sharpness;

    ImGui::EndDisabled();

    // RCAS
    {
        // xess or dlss version >= 2.5.1
        constexpr feature_version requiredDlssVersion = { 2, 5, 1 };
        const bool isDlss = currentBackend == Upscaler::DLSS || currentBackend == Upscaler::DLSS_on12;
        rcasEnabled = currentBackend == Upscaler::XeSS || (isDlss && currentFeature != nullptr && currentFeature->Version() >= requiredDlssVersion);

        // Determine current mode for the dropdown
        bool currentRcasEnabled = config->RcasEnabled.value_or(rcasEnabled);
        auto currentShader = Config::Instance()->SharpnessShader.value_or_default();

        int selectedMode = 0; // 0 = Upscaler's Default
        if (currentRcasEnabled)
        {
            if (currentShader == SharpenShader::RCAS)
                selectedMode = 1;
            else if (currentShader == SharpenShader::DepthAware)
                selectedMode = 2;
            else if (currentShader == SharpenShader::DepthAwareDAS)
                selectedMode = 3;
            else if (currentShader == SharpenShader::BabaNeural)
                selectedMode = 4;
            else if (currentShader == SharpenShader::OptiSharpen)
                selectedMode = 5;
        }

        const char* sharpenModes[] = { "Upscaler's default", "RCAS", "Depth Aware (RCAS)", "Depth Aware (DAS)", "Neural (BaBa)", "OptiSharpen" };

        if (ImGui::Combo("Method", &selectedMode, sharpenModes, IM_ARRAYSIZE(sharpenModes)))
        {
            if (selectedMode == 0)
            {
                config->RcasEnabled = false;
            }
            else
            {
                config->RcasEnabled = true;
                if (selectedMode == 1)
                    Config::Instance()->SharpnessShader = SharpenShader::RCAS;
                else if (selectedMode == 2)
                    Config::Instance()->SharpnessShader = SharpenShader::DepthAware;
                else if (selectedMode == 3)
                    Config::Instance()->SharpnessShader = SharpenShader::DepthAwareDAS;
                else if (selectedMode == 4)
                    Config::Instance()->SharpnessShader = SharpenShader::BabaNeural;
                else if (selectedMode == 5)
                    Config::Instance()->SharpnessShader = SharpenShader::OptiSharpen;
            }
        }

        ShowTooltip("Select the sharpening filter to apply.\n\n"
                    "Upscaler's default: Uses the sharpening provided by the upscaler.\n"
                    "RCAS: AMD's RCAS, modified for Contrast and MAS.\n"
                    "Depth Aware: Smarter sharpening with fewer artifacts (heavier).\n\n"
                    "By default uses a sharpening value provided by the game.\n"
                    "Select 'Override' under 'Sharpness' and adjust the slider to change it.");

        // Only show MAS and Advanced parameters if a custom sharpness mode is active
        if (selectedMode != 0)
        {
            ImGui::Spacing();

            if (bool overrideMotionSharpness = config->MotionSharpnessEnabled.value_or_default();
                ImGui::Checkbox("Enable Motion Adaptive Sharpness", &overrideMotionSharpness))
                config->MotionSharpnessEnabled = overrideMotionSharpness;
            ShowTooltip("Enables sharpness adjustments according to the motion");

            if (Config::Instance()->SharpnessShader.value_or_default() != SharpenShader::RCAS)
            {
                if (bool overrideMSDebug = config->MotionSharpnessDebug.value_or_default();
                    ImGui::Checkbox("DA + MAS Debug", &overrideMSDebug))
                    config->MotionSharpnessDebug = overrideMSDebug;

                ShowTooltip("Enable DA + MAS debug views\n"
                            "Blue tint for DA detected edges\n\n"
                            "More red areas will have more sharpness applied\n"
                            "Green areas will get reduced sharpness");

                if (auto ch = ScopedCollapsingHeader("Advanced DA Parameters"); ch.IsHeaderOpen())
                {
                    ScopedIndent indent {};
                    ImGui::Spacing();

                    if (bool clamp = config->DAClampOutput.value_or(false); ImGui::Checkbox("Clamp Output", &clamp))
                    {
                        if (clamp)
                            config->DAClampOutput = true;
                        else
                            config->DAClampOutput.reset();
                    }

                    ShowTooltip("Clamps the final image to the [0, 1] range.\n\n"
                                "Prevents overshoot artifacts such as bright halos or negative colors.\n"
                                "Recommended for LDR pipelines; optional for HDR depending on tone-mapping.\n\n"
                                "When not set OptiScaler controls it via upscalers HDR flag");

                    if (currentFeature->DepthLinear())
                    {
                        float depthBias = config->DADepthBias.value_or(0.0015f);
                        if (ImGui::SliderFloat("Depth Bias", &depthBias, 0.005f, 0.03f, "%.4f"))
                            config->DADepthBias = depthBias;

                        ShowTooltip("Ignores small depth differences before edge detection.\n\n"
                                    "Higher values reduce flickering and noise from minor depth changes, but may "
                                    "soften real geometry edges.\n"
                                    "Lower values preserve fine detail but can cause unstable or noisy edge "
                                    "detection.");

                        float depthScale = config->DADepthScale.value_or(250.0f);
                        if (ImGui::SliderFloat("Depth Scale", &depthScale, 100.0f, 600.0f, "%.1f"))
                            config->DADepthScale = depthScale;

                        ShowTooltip("Controls how strongly sharpening is reduced across depth edges.\n\n"
                                    "Higher values more aggressively prevent sharpening across object boundaries "
                                    "(reduces halos).\n"
                                    "Lower values allow more sharpening to pass across edges (sharper but "
                                    "riskier).");
                    }
                    else
                    {
                        float depthBias = config->DADepthBias.value_or(0.001f);
                        if (ImGui::SliderFloat("Depth Bias", &depthBias, 0.0001f, 0.003f, "%.4f"))
                            config->DADepthBias = depthBias;

                        ShowTooltip("Ignores small depth differences before edge detection.\n\n"
                                    "Higher values reduce flickering and noise from minor depth changes, but may "
                                    "soften real geometry edges.\n"
                                    "Lower values preserve fine detail but can cause unstable or noisy edge "
                                    "detection.");

                        float depthScale = config->DADepthScale.value_or(35.0f);
                        if (ImGui::SliderFloat("Depth Scale", &depthScale, 25.0f, 400.0f, "%.1f"))
                            config->DADepthScale = depthScale;

                        ShowTooltip("Controls how strongly sharpening is reduced across depth edges.\n\n"
                                    "Higher values more aggressively prevent sharpening across object boundaries "
                                    "(reduces halos).\n"
                                    "Lower values allow more sharpening to pass across edges (sharper but "
                                    "riskier).");
                    }

                    if (ImGui::Button("Reset Depth Values"))
                    {
                        config->DADepthBias.reset();
                        config->DADepthScale.reset();
                    }
                }
            }
            else
            {
                if (bool contrastEnabled = config->ContrastEnabled.value_or_default();
                    ImGui::Checkbox("Contrast Enabled", &contrastEnabled))
                    config->ContrastEnabled = contrastEnabled;

                ShowTooltip("Controls sharpness at high contrast areas.");

                ImGui::BeginDisabled(!config->ContrastEnabled.value_or_default());

                float contrast = config->Contrast.value_or_default();
                if (ImGui::SliderFloat("Contrast", &contrast, 0.0f, 2.0f, "%.2f"))
                    config->Contrast = contrast;

                ShowTooltip("Lowers sharpness at high contrast areas.");

                ImGui::EndDisabled();
            }

            ImGui::Spacing();

            if (auto ch = ScopedCollapsingHeader("Motion Adaptive Sharpness##2"); ch.IsHeaderOpen())
            {
                ScopedIndent indent {};
                ImGui::Spacing();

                ImGui::BeginDisabled(!config->MotionSharpnessEnabled.value_or_default());

                if (Config::Instance()->SharpnessShader.value_or_default() == SharpenShader::RCAS)
                {
                    if (bool overrideMSDebug = config->MotionSharpnessDebug.value_or_default();
                        ImGui::Checkbox("MAS Debug", &overrideMSDebug))
                        config->MotionSharpnessDebug = overrideMSDebug;
                    ShowTooltip("Areas that are more red will have more sharpness applied\n"
                                "Green areas will get reduced sharpness");
                }

                float motionSharpness = config->MotionSharpness.value_or_default();
                if (ImGui::SliderFloat("MotionSharpness", &motionSharpness, -1.0f, 1.0f, "%.3f"))
                    config->MotionSharpness = motionSharpness;

                ShowTooltip("Maximum amount of sharpness that motion can add or remove.\n\n"
                            "Negative values reduce sharpening in motion (recommended).\n"
                            "Positive values increase sharpening in motion.\n\n"
                            "The final adjustment scales with motion and is capped at this value.");

                float motionThreshod = config->MotionThreshold.value_or_default();
                if (ImGui::SliderFloat("MotionThreshod", &motionThreshod, 0.0f, 100.0f, "%.2f"))
                    config->MotionThreshold = motionThreshod;

                ShowTooltip("Minimum motion required before motion-based sharpening adjustment begins.\n\n"
                            "Higher values ignore small movements (more stable).\n"
                            "Lower values react to subtle motion (more sensitive).");

                float motionScale = config->MotionScaleLimit.value_or_default();
                if (ImGui::SliderFloat("MotionRange", &motionScale, 0.01f, 100.0f, "%.2f"))
                    config->MotionScaleLimit = motionScale;

                ShowTooltip("Defines the motion range over which the effect ramps from zero to full strength.\n\n"
                            "Values above the threshold are mapped into this range.\n"
                            "Larger values make the response smoother and more gradual.\n"
                            "Smaller values make the effect react more quickly and aggressively.");

                ImGui::EndDisabled();

                ImGui::Spacing();
                ImGui::Spacing();
            }
        }
    }
}

void MenuCommon::RenderNeuralLookTab(RenderMenuContext& ctx)
{
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;

    GnuUi::SectionHeader("3D Neural Look (DLSS 5-Style)");

    bool nlEnabled = config->NeuralLookEnabled.value_or_default();
    if (GnuUi::Checkbox("Enable 3D Neural Look", &nlEnabled))
        config->NeuralLookEnabled = nlEnabled;
    ShowTooltip("Pre-Upscale 1:1 3D-Guided Neural Rendering pipeline (DX12 & Vulkan, before DLSS/FSR/XeSS):\n"
                "- Exact render-res alignment eliminates character/object silhouette outlines & depth lag\n"
                "- 5-Mip Hi-Z Depth + Color Pyramid & Scene L1 SH directional lighting\n"
                "- Trained 1/8-res ConvNeXt-Nano v3 (Fabric/Sand/Soil/Grass/Skin/Hard) + 3D Bilateral Grid\n"
                "- Visibility-Bitmask SSGI + Bent Normals + GGX SSR + 1-Pass 9-Tap À-Trous + Filmic Shoulder");

    if (currentFeature != nullptr)
    {
        const int tier = currentFeature->NeuralLookActiveTier();
        const auto gpuMs = currentFeature->LastNeuralLookTime();
        const char* tierName = (tier == 2) ? "Full (Pre-Upscale: 2-slice SSGI + 12-step SSR + 1-pass Denoise)"
                               : (tier == 1) ? "Medium (Pre-Upscale: 2-slice SSGI + 8-step SSR + 1-pass Denoise)"
                               : (tier == 0) ? "Light (Pre-Upscale: 1-slice SSGI + 1-pass Denoise + Neural Grid)"
                                             : "Inactive / DX11 unsupported";
        if (nlEnabled && gpuMs.has_value())
            ImGui::TextDisabled("Active Tier: %s | GPU Pass: %.2f ms", tierName, gpuMs.value());
        else
            ImGui::TextDisabled("Active Tier: %s", tierName);
    }

    ImGui::BeginDisabled(!nlEnabled);

    int preset = config->NeuralLookPreset.value_or_default();
    const char* presetNames[] = { "Subtle", "Balanced", "Dramatic (DLSS 5)", "Ultra Cinematic" };
    if (ImGui::Combo("Look Preset", &preset, presetNames, IM_ARRAYSIZE(presetNames)))
    {
        config->NeuralLookPreset = preset;
        if (preset == 0) // Subtle
        {
            config->NeuralLookGiIntensity = 0.45f;
            config->NeuralLookAoIntensity = 0.40f;
            config->NeuralLookSsrIntensity = 0.45f;
            config->NeuralLookRelightIntensity = 0.30f;
            config->NeuralLookVolumetricGlow = 0.12f;
            config->NeuralLookDetail = 0.30f;
            config->NeuralLookSpecularRelief = 0.25f;
            config->NeuralLookToneContrast = 0.12f;
            config->NeuralLookSssIntensity = 0.40f;
            config->NeuralLookContactShadowIntensity = 0.35f;
        }
        else if (preset == 1) // Balanced
        {
            config->NeuralLookGiIntensity = 0.85f;
            config->NeuralLookAoIntensity = 0.80f;
            config->NeuralLookSsrIntensity = 0.80f;
            config->NeuralLookRelightIntensity = 0.65f;
            config->NeuralLookVolumetricGlow = 0.25f;
            config->NeuralLookDetail = 0.45f;
            config->NeuralLookSpecularRelief = 0.45f;
            config->NeuralLookToneContrast = 0.22f;
            config->NeuralLookSssIntensity = 0.70f;
            config->NeuralLookContactShadowIntensity = 0.65f;
        }
        else if (preset == 2) // Dramatic (DLSS 5)
        {
            config->NeuralLookGiIntensity = 1.25f;
            config->NeuralLookAoIntensity = 1.10f;
            config->NeuralLookSsrIntensity = 1.15f;
            config->NeuralLookRelightIntensity = 1.00f;
            config->NeuralLookVolumetricGlow = 0.45f;
            config->NeuralLookDetail = 0.60f;
            config->NeuralLookSpecularRelief = 0.55f;
            config->NeuralLookToneContrast = 0.38f;
            config->NeuralLookSssIntensity = 0.95f;
            config->NeuralLookContactShadowIntensity = 0.90f;
        }
        else // Ultra Cinematic
        {
            config->NeuralLookGiIntensity = 1.75f;
            config->NeuralLookAoIntensity = 1.50f;
            config->NeuralLookSsrIntensity = 1.60f;
            config->NeuralLookRelightIntensity = 1.50f;
            config->NeuralLookVolumetricGlow = 0.85f;
            config->NeuralLookDetail = 0.80f;
            config->NeuralLookSpecularRelief = 0.75f;
            config->NeuralLookToneContrast = 0.62f;
            config->NeuralLookSssIntensity = 1.25f;
            config->NeuralLookContactShadowIntensity = 1.25f;
        }
    }

    // Hot-swappable .nlmodel Look Pack selector
    {
        static std::vector<std::pair<std::string, std::filesystem::path>> cachedPacks;
        static bool packsLoaded = false;
        if (!packsLoaded)
        {
            cachedPacks = NLModel::DiscoverModelPacks(Util::DllPath().parent_path());
            packsLoaded = true;
        }

        const std::string curPack = config->NeuralLookModelPack.value_or_default();
        if (ImGui::BeginCombo("Neural Model Pack", curPack.c_str()))
        {
            for (const auto& [packName, _] : cachedPacks)
            {
                const bool selected = (packName == curPack);
                if (ImGui::Selectable(packName.c_str(), selected))
                    config->NeuralLookModelPack = packName;
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Refresh##NLModel"))
            cachedPacks = NLModel::DiscoverModelPacks(Util::DllPath().parent_path());
        ShowTooltip("Select hot-swappable .nlmodel weights from neural_look/ or 'default' built-in PBR weights.");
    }

    ImGui::Spacing();
    GnuUi::SectionHeader("Lighting & Reflections");

    float giIntensity = config->NeuralLookGiIntensity.value_or_default();
    if (ImGui::SliderFloat("GI Bounce", &giIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookGiIntensity = giIntensity;

    float aoIntensity = config->NeuralLookAoIntensity.value_or_default();
    if (ImGui::SliderFloat("Ambient Occlusion (AO)", &aoIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookAoIntensity = aoIntensity;

    float contactShadowIntensity = config->NeuralLookContactShadowIntensity.value_or_default();
    if (ImGui::SliderFloat("Contact Shadows", &contactShadowIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookContactShadowIntensity = contactShadowIntensity;

    float ssrIntensity = config->NeuralLookSsrIntensity.value_or_default();
    if (ImGui::SliderFloat("Roughness-Cone SSR", &ssrIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookSsrIntensity = ssrIntensity;

    float relightIntensity = config->NeuralLookRelightIntensity.value_or_default();
    if (ImGui::SliderFloat("Scene-Coherent Relighting", &relightIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookRelightIntensity = relightIntensity;

    float volGlow = config->NeuralLookVolumetricGlow.value_or_default();
    if (ImGui::SliderFloat("Volumetric Light Wrap", &volGlow, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookVolumetricGlow = volGlow;

    ImGui::Spacing();
    GnuUi::SectionHeader("Materials, Detail & Tone");

    float sssIntensity = config->NeuralLookSssIntensity.value_or_default();
    if (ImGui::SliderFloat("Skin & Foliage SSS", &sssIntensity, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookSssIntensity = sssIntensity;

    float nlDetail = config->NeuralLookDetail.value_or_default();
    if (ImGui::SliderFloat("Neural Bilateral Grid", &nlDetail, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookDetail = nlDetail;

    float specRelief = config->NeuralLookSpecularRelief.value_or_default();
    if (ImGui::SliderFloat("Specular Relief", &specRelief, 0.0f, 2.0f, "%.2f"))
        config->NeuralLookSpecularRelief = specRelief;

    float toneContrast = config->NeuralLookToneContrast.value_or_default();
    if (ImGui::SliderFloat("AgX Filmic Contrast", &toneContrast, 0.0f, 1.0f, "%.2f"))
        config->NeuralLookToneContrast = toneContrast;

    ImGui::Spacing();
    GnuUi::SectionHeader("Performance & Comparison");

    float maxGpuMs = config->NeuralLookMaxGpuMs.value_or_default();
    if (ImGui::SliderFloat("Max GPU Budget (ms)", &maxGpuMs, 0.25f, 5.0f, "%.2f ms"))
        config->NeuralLookMaxGpuMs = maxGpuMs;
    ShowTooltip("Auto-steps down SSGI/SSR rays or falls back to Light mode if GPU pass time exceeds this budget.");

    float splitScreen = config->NeuralLookSplitScreen.value_or_default();
    if (ImGui::SliderFloat("Split-Screen Compare", &splitScreen, 0.0f, 1.0f,
                           (splitScreen > 0.01f && splitScreen < 0.99f) ? "Split %.0f%%" : "Off"))
    {
        config->NeuralLookSplitScreen = splitScreen;
    }
    ShowTooltip("Drag between 1%% and 99%% to compare Original (left) vs. 3D Neural Look (right) live.");

    bool useGBuffers = config->NeuralLookUseGBuffers.value_or_default();
    if (GnuUi::Checkbox("Use Ray Reconstruction G-Buffers", &useGBuffers))
        config->NeuralLookUseGBuffers = useGBuffers;
    ShowTooltip("Overrides neural predictions with GBuffer.Normals, Albedo, Roughness, Metallic, and Subsurface when supplied.");

    bool worldHash = config->NeuralLookWorldHashEnabled.value_or_default();
    if (GnuUi::Checkbox("World-Space Radiance Cache (Multi-Bounce / Off-Screen)", &worldHash))
        config->NeuralLookWorldHashEnabled = worldHash;
    ShowTooltip("Caches surface radiance in a 3D world hash grid when camera pose is available (via FG/Streamline).");

    int debugView = config->NeuralLookDebugView.value_or_default();
    const char* debugViews[] = {
        "Off",
        "GI Bounce",
        "Contact AO",
        "Normals",
        "Bilateral Neural Grid",
        "SSR Reflections",
        "Material Priors (Rough/Metal/Skin)",
        "Skin SSS & Contact Shadows",
        "World Radiance Cache",
        "Semantic Materials (Fabric/Sand/Soil/Grass)"
    };
    if (ImGui::Combo("Debug View##NL", &debugView, debugViews, IM_ARRAYSIZE(debugViews)))
        config->NeuralLookDebugView = debugView;

    ImGui::EndDisabled();
}

void MenuCommon::RenderUpscaleRatioSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    // GNU ADAPTIVE QUALITY (GAQ AUTO-DRS) ---
    GnuUi::SectionHeader("GNU Adaptive Quality (Auto-DRS)");

    bool gaqEnabled = config->GaqEnabled.value_or_default();
    if (GnuUi::Checkbox("Enable GAQ Auto-DRS", &gaqEnabled))
    {
        config->GaqEnabled = gaqEnabled;
        config->SaveIni();
        if (gaqEnabled)
            ReInitUpscaler();
    }
    GnuUi::HelpWithLiveAdvice(
        "Dynamically adjusts internal render scale using a GPU-time and sleep-aware PID controller to maintain your target framerate.",
        [&]() -> std::string
        {
            const auto fs = FrameStats::Compute();
            const float targetFps = std::max(20.0f, config->GaqTargetFps.value_or_default());
            const float targetMs = 1000.0f / targetFps;
            if (!gaqEnabled)
            {
                return fs.samples >= 30
                           ? std::format("Live output: Off. Present avg {:.1f} FPS (1% low {:.1f} FPS). Enable to protect frame time during GPU spikes.",
                                         fs.avgFps, fs.low1Fps)
                           : "Live output: Off. Enable when GPU load varies widely across scenes.";
            }
            if (State::Instance().gaqCpuBound)
                return std::format("Live output: CPU-bound detected (active {:.2f} ms vs {:.2f} ms target). Lower GAQ Target FPS or lighten CPU settings; lower res cannot fix CPU limits.",
                                   State::Instance().lastActiveFrameMs, targetMs);
            return std::format("Live output: Scale {:.2f}x | Active frame {:.2f} ms vs {:.2f} ms target (avg {:.1f} FPS).",
                               GaqController::Instance().CurrentRatio(), State::Instance().lastActiveFrameMs, targetMs,
                               fs.samples >= 30 ? fs.avgFps : 0.0f);
        });

    if (gaqEnabled)
    {
        float gaqTarget = config->GaqTargetFps.value_or_default();
        ImGui::SetNextItemWidth(150.0f * menuResScale);
        if (ImGui::SliderFloat("GAQ Target FPS", &gaqTarget, 30.0f, 240.0f, "%.0f FPS", ImGuiSliderFlags_AlwaysClamp))
        {
            config->GaqTargetFps = gaqTarget;
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            config->SaveIni();
            ReInitUpscaler();
        }
        GnuUi::HelpWithLiveAdvice(
            "Target base frame rate for GAQ Auto-DRS (recommended: 90% of stable GPU headroom or base FPS under FG).",
            [&]() -> std::string
            {
                const auto fs = FrameStats::Compute();
                if (State::Instance().gaqCpuBound && fs.samples >= 30)
                    return std::format("Live output: CPU-bound near {:.1f} avg FPS — lower GAQ Target FPS to ~{:.0f} so GAQ holds high native clarity.",
                                       fs.avgFps, std::max(30.0f, fs.avgFps * 0.90f));
                if (fs.samples >= 30 && fs.avgFps < gaqTarget * 0.90f)
                    return std::format("Live output: Running below target ({:.1f} vs {:.0f} FPS). Raise GAQ MaxRatio or lower target toward {:.0f} FPS.",
                                       fs.avgFps, gaqTarget, std::max(30.0f, fs.avgFps));
                return fs.samples >= 30
                           ? std::format("Live output: Present {:.1f} FPS (1% low {:.1f}) tracking {:.0f} FPS target cleanly.",
                                         fs.avgFps, fs.low1Fps, gaqTarget)
                           : std::format("Live output: Targeting {:.0f} FPS ({:.2f} ms frame budget).", gaqTarget,
                                         1000.0f / std::max(1.0f, gaqTarget));
            });

        float motionBoost = config->GaqMotionBoost.value_or_default();
        ImGui::SetNextItemWidth(150.0f * menuResScale);
        if (ImGui::SliderFloat("GAQ Motion Boost", &motionBoost, 0.0f, 0.6f, "+%.2fx", ImGuiSliderFlags_AlwaysClamp))
            config->GaqMotionBoost = motionBoost;
        if (ImGui::IsItemDeactivatedAfterEdit())
            config->SaveIni();
        GnuUi::HelpWithLiveAdvice(
            "Temporarily boosts upscale ratio during fast camera/mouse turns and decays smoothly when stationary (recommended: 0.15-0.25x).",
            [&]() -> std::string
            {
                const auto fs = FrameStats::Compute();
                if (motionBoost <= 0.01f)
                    return "Live output: Disabled (+0.00x). Raise to +0.20x if fast camera pans drop GPU headroom.";
                if (fs.samples >= 30 && fs.low1Fps < fs.avgFps * 0.65f)
                    return std::format("Live output: 1% low ({:.1f}) dips below avg ({:.1f} FPS). Dial Motion Boost down toward 0.10x if resolution steps hitch pans.",
                                       fs.low1Fps, fs.avgFps);
                return std::format("Live output: +{:.2f}x transient turn headroom active without waiting on the 500 ms steady PID dwell.",
                                   motionBoost);
            });

        {
            const auto fs = FrameStats::Compute();
            if (fs.samples >= 30)
                ImGui::TextDisabled("Present FPS: avg %.1f | 1%% low %.1f | 0.1%% low %.1f (%zu frames)", fs.avgFps,
                                    fs.low1Fps, fs.low01Fps, fs.samples);
            else
                ImGui::TextDisabled("Present FPS: collecting samples...");
            ImGui::SameLine(0.0f, 12.0f);
            if (GnuUi::Button("Reset##framestats"))
                FrameStats::Reset();
        }
        float currentGaqRatio = GaqController::Instance().CurrentRatio();
        ImGui::TextDisabled("GAQ Live Scale: %.2fx (%.1f%% resolution)", currentGaqRatio, (1.0f / currentGaqRatio) * 100.0f);
        ImGui::TextDisabled("GAQ Active Frame: %.2f ms%s", State::Instance().lastActiveFrameMs,
                            State::Instance().gaqCpuBound ? " | CPU-bound: resolution has no effect, holding minimum ratio" : "");
        ImGui::SameLine(0.0f, 12.0f);
        if (GnuUi::Button("Sync Scale##gaq"))
        {
            ReInitUpscaler();
        }
        GnuUi::Help("Forces the game engine to re-query the new dynamic render resolution immediately.");
        ImGui::Spacing();
    }

    // UPSCALE RATIO OVERRIDE -----------------

    auto minSliderLimit = config->ExtendedLimits.value_or_default() ? 0.1f : 1.0f;
    auto maxSliderLimit = config->ExtendedLimits.value_or_default() ? 6.0f : 3.0f;

    SectionTitle("Upscale Ratio Override");

    if (ImGui::BeginTable("ratioOverride", 2, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableNextColumn();

        if (bool upOverride = config->UpscaleRatioOverrideEnabled.value_or_default();
            ImGui::Checkbox("Override all", &upOverride))
        {
            config->UpscaleRatioOverrideEnabled = upOverride;

            if (upOverride)
                config->QualityRatioOverrideEnabled = false;
        }
        ShowTooltip("Overrides every upscaler preset with the set value\n\n"
                    "1.5x on a 1080p screen means an internal res of 720p\n"
                    "1080 / 1.5 = 720");

        ImGui::TableNextColumn();

        if (bool qOverride = config->QualityRatioOverrideEnabled.value_or_default();
            ImGui::Checkbox("Override per quality preset", &qOverride))
        {
            config->QualityRatioOverrideEnabled = qOverride;

            if (qOverride)
                config->UpscaleRatioOverrideEnabled = false;
        }

        ShowTooltip("Lets you override each preset's ratio individually\n"
                    "Note that not every game supports every quality preset\n\n"
                    "1.5x on a 1080p screen means internal resolution of 720p\n"
                    "1080 / 1.5 = 720");

        ImGui::EndTable();
    }

    if (config->UpscaleRatioOverrideEnabled.value_or_default())
    {
        float urOverride = config->UpscaleRatioOverrideValue.value_or_default();
        ImGui::SliderFloat("All Ratios", &urOverride, minSliderLimit, maxSliderLimit, "%.3f");
        config->UpscaleRatioOverrideValue = urOverride;
    }

    if (config->QualityRatioOverrideEnabled.value_or_default())
    {
        float qDlaa = config->QualityRatio_DLAA.value_or_default();
        if (ImGui::SliderFloat("DLAA", &qDlaa, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_DLAA = qDlaa;

        float qUq = config->QualityRatio_UltraQuality.value_or_default();
        if (ImGui::SliderFloat("Ultra Quality", &qUq, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_UltraQuality = qUq;

        float qQ = config->QualityRatio_Quality.value_or_default();
        if (ImGui::SliderFloat("Quality", &qQ, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_Quality = qQ;

        float qB = config->QualityRatio_Balanced.value_or_default();
        if (ImGui::SliderFloat("Balanced", &qB, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_Balanced = qB;

        float qP = config->QualityRatio_Performance.value_or_default();
        if (ImGui::SliderFloat("Performance", &qP, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_Performance = qP;

        float qUp = config->QualityRatio_UltraPerformance.value_or_default();
        if (ImGui::SliderFloat("Ultra Performance", &qUp, minSliderLimit, maxSliderLimit, "%.3f"))
            config->QualityRatio_UltraPerformance = qUp;
    }
}

void MenuCommon::RenderOutputScalingSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    // OUTPUT SCALING -----------------------------
    // if (state.api == DX12 || state.api == DX11)
    {
        // if motion vectors are not display size
        const bool mvDisabled = currentFeature != nullptr && !currentFeature->LowResMV() &&
                                currentFeature->RenderWidth() != currentFeature->DisplayWidth();
        ImGui::BeginDisabled(mvDisabled);

        SectionTitle("Output Scaling");

        float defaultRatio = 1.5f;

        if (_ssRatio == 0.0f)
        {
            _ssRatio = config->OutputScalingMultiplier.value_or(defaultRatio);
            _ssEnabled = config->OutputScalingEnabled.value_or_default();
            _ssDownsampler = config->OutputScalingDownscaler.value_or_default();
        }

        const bool isOverDisplay = currentFeature != nullptr && currentFeature->RenderWidth() > currentFeature->DisplayWidth();
        ImGui::BeginDisabled((currentBackend == Upscaler::XeSS || currentBackend == Upscaler::DLSS ||
                              currentBackend == Upscaler::DLSS_on12) && isOverDisplay);
        ImGui::Checkbox("Enable", &_ssEnabled);
        ImGui::EndDisabled();

        ShowTooltip("Upscales the image internally to a higher output resolution\n"
                    "then downscales it back to your display resolution\n\n"
                    "Values <1.0 make the upscaler cheaper\n"
                    "Values >1.0 make image sharper at the cost of performance\n\n"
                    "If greyed out, please check Git Wiki - Unreal Engine tweaks\n\n"
                    "Target res and total ratio at the bottom (max. total 3.0!)");

        ImGui::SameLine(0.0f, 6.0f);

        ImGui::BeginDisabled(!_ssEnabled);
        {
            ImGui::PushItemWidth(105.0f * menuResScale);

            // clang-format off
                    std::vector<MenuOption<Scaler>> ds_options = {
                        { Scaler::FSR1, "FSR1",
                            "Default option.\nGood enough image quality and very fast." },
                        { Scaler::Bicubic, "Bicubic",
                            "Fastest traditional option.\nProduces a very soft/blurry image, but might be okay for downscaling." },
                        { Scaler::CatmullRom, "Catmull-Rom",
                            "Designed primarily for downscaling.\nRetains good contrast with minimal artefacts, but softer than Lanczos." },
                        { Scaler::Lanczos2, "Lanczos2",
                            "Lighter and faster than Lanczos3.\nLess prone to ringing artefacts, but slightly blurrier." },
                        { Scaler::Lanczos3, "Lanczos3",
                            "Heavier version of Lanczos2.\nOffers the sharpest image, but is the most prone to ringing.\nConsidered the best along with Kaiser3." },
                        { Scaler::Kaiser2, "Kaiser2",
                            "Similar to Lanczos2.\nSmoother and less prone to artefacts than Lanczos, but slightly blurrier." },
                        { Scaler::Kaiser3, "Kaiser3",
                            "Similar to Lanczos3.\nFar less prone to artefacting than Lanczos3, but much heavier on the GPU.\nConsidered the best along with Lanczos3." },
                        { Scaler::Magic, "MAGIC",
                            "Specialised to prevent artifacts.\nEliminates harsh halos for a natural look, but can appear slightly soft." }
                    };
            // clang-format on

            const bool isUpsampleRatio = _ssRatio < 1.0f;
            const std::string disabledReason = "Only FSR1 and Bicubic are supported when Ratio is below 1.0.";

            for (auto& opt : ds_options)
            {
                if (isUpsampleRatio && opt.value > Scaler::Bicubic)
                    opt.set_disabled(true, opt.tooltip + "\n\n" + disabledReason);
            }

            if (isUpsampleRatio && _ssDownsampler > Scaler::Bicubic)
                _ssDownsampler = Scaler::FSR1;

            PopulateCombo("Downscaler", _ssDownsampler, ds_options);

            ImGui::PopItemWidth();
        }
        ImGui::EndDisabled();

        bool applyEnabled = !mvDisabled && (_ssEnabled != config->OutputScalingEnabled.value_or_default() ||
                            _ssRatio != config->OutputScalingMultiplier.value_or(defaultRatio) ||
                            _ssDownsampler != config->OutputScalingDownscaler.value_or_default());

        ImGui::BeginDisabled(!applyEnabled);
        if (ImGui::Button("Apply Change"))
        {
            config->OutputScalingEnabled = _ssEnabled;
            config->OutputScalingMultiplier = _ssRatio;

            if (_ssRatio < 1.0f && _ssDownsampler > Scaler::Bicubic)
                _ssDownsampler = Scaler::FSR1;

            config->OutputScalingDownscaler = _ssDownsampler;

            const bool usesDlssd = currentFeature != nullptr && currentFeature->GetUpscalerType() == Upscaler::DLSSD;
            if (usesDlssd)
                state.newBackend = Upscaler::DLSSD;
            else
                state.newBackend = currentBackend;

            MARK_ALL_BACKENDS_CHANGED();
        }
        ImGui::EndDisabled();

        if (mvDisabled)
        {
            ImGui::TextColored(StatusWarn(), "Display-res motion vectors detected; Output Scaling is unsupported in this engine mode.");
        }

        const bool isRenderOverDisplay = currentFeature != nullptr && currentFeature->RenderWidth() > currentFeature->DisplayWidth();
        ImGui::BeginDisabled(!_ssEnabled || isRenderOverDisplay);
        ImGui::SliderFloat("Ratio", &_ssRatio, 0.5f, 3.0f, "%.2f");
        ImGui::EndDisabled();

        if (currentFeature != nullptr && !currentFeature->IsFrozen())
        {
            ImGui::Text("Output Scaling is %s, Target Res: %dx%d (%.2f)\nJitter Count: %d",
                        config->OutputScalingEnabled.value_or_default() ? "ENABLED" : "DISABLED",
                        (uint32_t) (currentFeature->DisplayWidth() * _ssRatio),
                        (uint32_t) (currentFeature->DisplayHeight() * _ssRatio),
                        ((float) currentFeature->DisplayWidth() * _ssRatio) / (float) currentFeature->RenderWidth(),
                        currentFeature->JitterCount());
        }

        ImGui::EndDisabled();
    }
}

void MenuCommon::RenderInitFlagsSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;

    if (currentFeature == nullptr || currentFeature->IsFrozen())
        return;

    // INIT -----------------------------
    SectionTitle("Init Flags");

    if (ImGui::BeginTable("init", 2, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();

        // AutoExposure is always enabled for XeSS with native Dx11
        bool autoExposureDisabled = state.api == API::DX11 && currentBackend == Upscaler::XeSS;
        ImGui::BeginDisabled(autoExposureDisabled);

        if (bool autoExposure = currentFeature->AutoExposure(); ImGui::Checkbox("Auto Exposure", &autoExposure))
        {
            config->AutoExposure = autoExposure;
            ReInitUpscaler();
        }
        ShowTooltip("Some Unreal Engine games need this\n\n"
                    "Try using if colours flickering or\n"
                    "objects have ghosting trails");
        ShowResetButton(&config->AutoExposure, "R");

        ImGui::EndDisabled();

        ImGui::TableNextColumn();
        if (bool depth = currentFeature->DepthInverted(); ImGui::Checkbox("Depth Inverted", &depth))
        {
            config->DepthInverted = depth;
            ReInitUpscaler();
        }
        ShowTooltip("You shouldn't need to change it");
        ShowResetButton(&config->DepthInverted, "R##2");

        ImGui::TableNextColumn();
        if (bool hdr = currentFeature->IsHdr(); ImGui::Checkbox("HDR", &hdr))
        {
            config->HDR = hdr;
            ReInitUpscaler();
        }
        ShowTooltip("Might help with purple hue in some games");
        ShowResetButton(&config->HDR, "R##1");

        ImGui::TableNextColumn();
        if (bool jitter = currentFeature->JitteredMV(); ImGui::Checkbox("Jitter Cancellation", &jitter))
        {
            config->JitterCancellation = jitter;
            ReInitUpscaler();
        }
        ShowTooltip("Fix for games that send motion data with preapplied jitter");
        ShowResetButton(&config->JitterCancellation, "R##3");

        ImGui::TableNextColumn();
        if (bool mv = !currentFeature->LowResMV(); ImGui::Checkbox("Display Res. MV", &mv))
        {
            config->DisplayResolution = mv;

            // Disable output scaling when
            // Display res MV is active
            if (mv)
            {
                config->OutputScalingEnabled = false;
                _ssEnabled = false;
            }

            ReInitUpscaler();
        }
        ShowTooltip("Mostly a fix for Unreal Engine games\n"
                    "Top left part of the screen will be blurry");
        ShowResetButton(&config->DisplayResolution, "R##4");

        ImGui::TableNextColumn();
        ImGui::BeginDisabled(currentBackend != Upscaler::FFX && currentBackend != Upscaler::FFX_on12);

        if (bool drs = currentFeature->DynamicResolution(); ImGui::Checkbox("Dynamic Res. (DRS)", &drs))
        {
            config->DynamicResolution = drs;
            ReInitUpscaler();
        }
        ShowTooltip("Enable if the game uses dynamic resolution\n"
                    "Prevents FSR 4 from switching models when the render size changes");
        ShowResetButton(&config->DynamicResolution, "R##5");

        ImGui::EndDisabled();

        ImGui::TableNextColumn();
        auto accessToReactiveMask = currentFeature->AccessToReactiveMask();
        ImGui::BeginDisabled(!accessToReactiveMask);

        bool canUseReactiveMask =
            accessToReactiveMask && currentBackend != Upscaler::DLSS && currentBackend != Upscaler::DLSS_on12 &&
            (currentBackend != Upscaler::XeSS || currentFeature->Version() >= feature_version { 2, 0, 1 });

        bool disableReactiveMask = config->DisableReactiveMask.value_or(!canUseReactiveMask);

        if (ImGui::Checkbox("Disable Reactive Mask", &disableReactiveMask))
        {
            config->DisableReactiveMask = disableReactiveMask;

            if (currentBackend == Upscaler::XeSS)
            {
                state.newBackend = currentBackend;
                MARK_ALL_BACKENDS_CHANGED();
            }
        }

        ImGui::EndDisabled();

        if (accessToReactiveMask)
            ShowTooltip("Allows the use of a Reactive mask\n"
                        "Keep in mind that a Reactive mask sent to DLSS\n"
                        "will not produce a good image in combination with FSR/XeSS");
        else
            ShowTooltip("Option disabled because the game doesn't provide a Reactive mask");

        ImGui::EndTable();
    }

    if (currentFeature->AccessToReactiveMask())
    {
        ImGui::BeginDisabled(config->DisableReactiveMask.value_or(false));

        auto useAsTransparency = config->FsrUseMaskForTransparency.value_or_default();
        if (ImGui::Checkbox("Use Reactive Mask as Transparency Mask", &useAsTransparency))
            config->FsrUseMaskForTransparency = useAsTransparency;

        ImGui::EndDisabled();
    }

    if (currentFeature->AccessToReactiveMask() && currentBackend != Upscaler::DLSS &&
        currentBackend != Upscaler::DLSS_on12)
    {
        ImGui::BeginDisabled(config->DisableReactiveMask.value_or(currentBackend == Upscaler::XeSS));

        bool binaryMask = state.api == Vulkan || currentBackend == Upscaler::XeSS;
        auto defaultBias = binaryMask ? 0.0f : 0.45f;
        auto maskBias = config->DlssReactiveMaskBias.value_or(defaultBias);

        if (!binaryMask)
        {
            if (ImGui::SliderFloat("React. Mask Bias", &maskBias, 0.0f, 0.9f, "%.2f"))
                config->DlssReactiveMaskBias = maskBias;

            ShowTooltip("Values above 0 activate usage of Reactive mask");
        }
        else
        {
            bool useRM = maskBias > 0.0f;
            if (ImGui::Checkbox("Use Binary Reactive Mask", &useRM))
            {
                if (useRM)
                    config->DlssReactiveMaskBias = 0.45f;
                else
                    config->DlssReactiveMaskBias.reset();
            }
        }

        ImGui::EndDisabled();
    }
}

void MenuCommon::RenderMagnifierSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;

    // Magnifier -----------------------------
    ImGui::Spacing();
    if (auto ch = ScopedCollapsingHeader("Magnifier"); ch.IsHeaderOpen())
    {
        ScopedIndent indent {};
        ImGui::Spacing();

        bool magnifierEnabled = config->MagnifierEnabled.value_or_default();
        if (ImGui::Checkbox("Enable Magnifier", &magnifierEnabled))
            config->MagnifierEnabled = magnifierEnabled;

        ImGui::BeginDisabled(!magnifierEnabled);

        float magnifierSize = config->MagnifierSize.value_or_default();
        if (ImGui::SliderFloat("Size", &magnifierSize, 5.0f, 50.0f, "%.1f%% of screen"))
            config->MagnifierSize = magnifierSize;

        int zoomFactor = config->MagnifierZoomFactor.value_or_default();
        if (ImGui::SliderInt("Zoom Factor", &zoomFactor, 2, 20, "%dx"))
            config->MagnifierZoomFactor = zoomFactor;

        float borderSize = config->MagnifierBorderSize.value_or_default();
        if (ImGui::SliderFloat("Border Size", &borderSize, 0.0f, 2.0f, "%.2f%% of screen"))
            config->MagnifierBorderSize = borderSize;

        ImGui::Separator();
        ImGui::Text("Positioning");

        bool staticMode = config->MagnifierStaticPosX.has_value() && config->MagnifierStaticPosY.has_value();
        if (staticMode)
        {
            float staticX = config->MagnifierStaticPosX.value();
            if (ImGui::SliderFloat("Static Pos X", &staticX, 0.0f, 100.0f, "%.1f%%"))
                config->MagnifierStaticPosX = staticX;

            float staticY = config->MagnifierStaticPosY.value();
            if (ImGui::SliderFloat("Static Pos Y", &staticY, 0.0f, 100.0f, "%.1f%%"))
                config->MagnifierStaticPosY = staticY;

            if (ImGui::Button("Reset Static Position (Follow Cursor)"))
            {
                config->MagnifierStaticPosX.reset();
                config->MagnifierStaticPosY.reset();
            }
        }
        else
        {
            // Button to initialize static position mode
            if (ImGui::Button("Set Static Position"))
            {
                config->MagnifierStaticPosX = 50.0f;
                config->MagnifierStaticPosY = 50.0f;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(Currently following cursor)");

            float offsetX = config->MagnifierCursorOffsetX.value_or_default();
            if (ImGui::SliderFloat("Cursor Offset X", &offsetX, -300.0f, 300.0f, "%.0f px"))
                config->MagnifierCursorOffsetX = offsetX;

            float offsetY = config->MagnifierCursorOffsetY.value_or_default();
            if (ImGui::SliderFloat("Cursor Offset Y", &offsetY, -300.0f, 300.0f, "%.0f px"))
                config->MagnifierCursorOffsetY = offsetY;
        }

        ImGui::EndDisabled();
        ImGui::Spacing();
    }
}

// List loaded ASI plugins, with their version when the file has one
static std::vector<std::string> ListedAsiPlugins(State& state)
{
    std::vector<std::string> names;
    std::lock_guard<std::mutex> lock(state.loadedAsiPluginsMutex);
    for (const auto& plugin : state.loadedAsiPlugins)
    {
        if (plugin.version.empty())
            names.push_back(plugin.name);
        else
            names.push_back(std::format("{} ({})", plugin.name, plugin.version));
    }
    return names;
}

// Modular Quirks / ASI tab
static bool QuirksTabVisible(State& state) { return !state.detectedQuirks.empty() || !ListedAsiPlugins(state).empty(); }
static const char* QuirksTabLabel(State& state)
{
    const bool quirks = !state.detectedQuirks.empty();
    const bool asi = !ListedAsiPlugins(state).empty();
    if (quirks && asi)
        return "Quirks and ASI";
    return asi ? "ASI" : "Quirks";
}

void MenuCommon::RenderQuirksSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;

    const auto asiPlugins = ListedAsiPlugins(state);

    // QUIRKS -----------------------------
    if (ScopedCard::Shows("active_quirks") && state.detectedQuirks.size() > 0)
    {
        ScopedCard card { "Active Quirks" };

        for (const auto& quirk : state.detectedQuirks)
        {
            ImGui::TextWrapped("%s", quirk.c_str());
        }
    }

    // ASI PLUGINS -----------------------------
    if (ScopedCard::Shows("loaded_asi_plugins") && asiPlugins.size() > 0)
    {
        ScopedCard card { "Loaded ASI Plugins" };
        for (const auto& name : asiPlugins)
        {
            ImGui::TextWrapped("%s", name.c_str());
        }
    }
}

void MenuCommon::RenderAdvancedSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;

    const bool upscalerActive = currentFeature != nullptr && !currentFeature->IsFrozen();
    const bool nonDlssActive =
        upscalerActive && currentBackend != Upscaler::DLSS && currentBackend != Upscaler::DLSS_on12;

    // SPOOFING/HOOKING -----------------------------
    if (ScopedCard::Shows("spoofing") && nonDlssActive)
    {
        ScopedCard card { "Spoofing" };

        if (ImGui::BeginTable("hooking", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();
            ConfigCheckbox("DXGI Spoofing", config->DxgiSpoofing,
                           "Enable Nvidia GPU spoofing for DXGI adapter\n"
                           "Detailed modifications available in the INI",
                           true);

            ImGui::TableNextColumn();
            ConfigCheckbox("Ntdll Hooks", config->UseNtdllHooks,
                           "Only hook ntdll.dll methods\n"
                           "Disable for switching back to kernel hooks",
                           true);

            if (state.api == Vulkan)
            {
                ImGui::TableNextColumn();
                ConfigCheckbox("VLK Spoofing", config->VulkanSpoofing,
                               "Enable Nvidia GPU spoofing for Vulkan\n"
                               "Detailed modifications available in the INI",
                               true);

                ImGui::TableNextColumn();
                ConfigCheckbox("VLK Extension Spoofing", config->VulkanExtensionSpoofing,
                               "Enable Nvidia Extension spoofing for Vulkan\n"
                               "Detailed modifications available in the INI",
                               true);
            }

            ImGui::TableNextColumn();
            ConfigCheckbox("Disable Overlays", config->DisableOverlays,
                           "Disable supported overlays (autoenabled with OptiFG)\n"
                           "Including Steam Input (controller issues)",
                           true);

            ImGui::EndTable();
        }
    }

    // PLUGINS/MISC -----------------------------
    if (ScopedCard::Shows("plugins"))
    {
        ScopedCard card { "Startup" };

        if (ImGui::BeginTable("plugins", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();
            ConfigCheckbox("Load ASI plugins", config->LoadAsiPlugins,
                           "Let OptiScaler load *.asi files from plugins folder", true);

            ImGui::TableNextColumn();
            ConfigCheckbox("Disable Splash message", config->DisableSplash,
                           "Disables Startup Splash message (bottom left corner)", true);

            ImGui::TableNextColumn();
            ConfigCheckbox("Check for Update", config->CheckForUpdate,
                           "Enable checking Github for latest version\n"
                           "Only works on stable/final releases",
                           true);

            ImGui::EndTable();
        }
    }

    // SHADERS, LIMITS AND DRS -----------------------------
    if (ScopedCard::Shows("shaders_limits"))
    {
        ScopedCard card { "Shaders" };

        if (ImGui::BeginTable("limits", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();
            if (ConfigCheckbox("Use Precompiled Shaders", config->UsePrecompiledShaders))
            {
                state.newBackend = currentBackend;
                MARK_ALL_BACKENDS_CHANGED();
            }

            // DRS
            ImGui::TableNextColumn();
            ConfigCheckbox("DRS Override Minimum", config->DrsMinOverrideEnabled,
                           "Dynamic Resolution Scaling\nFix for games ignoring official DRS limits");

            ImGui::TableNextColumn();
            if (upscalerActive)
                ConfigCheckbox("Enable Extended Limits", config->ExtendedLimits,
                               "Extended sliders limit for quality presets\n\n"
                               "Using this option changes resolution detection logic\n"
                               "and might cause issues and crashes!");

            ImGui::TableNextColumn();
            ConfigCheckbox("DRS Override Maximum", config->DrsMaxOverrideEnabled,
                           "Dynamic Resolution Scaling\nFix for games ignoring official DRS limits");

            ImGui::TableNextColumn();
            ConfigCheckbox("DX12 Async Compute", config->Dx12AsyncCompute, nullptr);
            GnuUi::HelpWithLiveAdvice(
                "Offloads deferred Output Scaling, RCAS, and Magnifier compute passes onto a dedicated async compute queue.",
                [&]() -> std::string
                {
                    const auto fs = FrameStats::Compute();
                    const bool isAsync = config->Dx12AsyncCompute.value_or_default();
                    if (!isAsync)
                        return state.lastUpscalerGpuMs > 2.5
                                   ? std::format("Live output: Off (upscaler {:.2f} ms). Usually keep Off on native DX12; test On only on bridge paths.",
                                                 state.lastUpscalerGpuMs)
                                   : "Live output: Recommended Off on native DX12 (post-passes run inline on the game's command list).";
                    return (fs.samples >= 30 && fs.low1Fps < fs.avgFps * 0.65f)
                               ? std::format("Live output: 1% low ({:.1f} FPS) trails avg ({:.1f} FPS); try turning Off if cross-queue waits stall.",
                                             fs.low1Fps, fs.avgFps)
                               : "Live output: Enabled. Turn Off if frame-time variance increases under Proton/VKD3D.";
                },
                "DX12.AsyncCompute");

            ImGui::TableNextColumn();
            ConfigCheckbox("DX12 Packed 32-bit Buffers", config->Dx12PackedBuffers,
                           "Uses R11G11B10_FLOAT instead of RGBA16F for intermediate compute buffers to halve bandwidth");

            ImGui::TableNextColumn();
            ConfigCheckbox("DX12 CmdList Fast Path", config->Dx12CmdListFastPath,
                           "Lock-free bypass and TLS command-list cache for D3D12 hooks when idle or recording repeatedly");

            ImGui::EndTable();
        }
    }

    if (!nonDlssActive)
        return;

    // BARRIERS -----------------------------
    if (ScopedCard::Shows("barriers"))
    {
        ScopedCard card { "Resource Barriers" };

        if (ImGui::BeginTable("barriers", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();
            AddResourceBarrier("Color", &config->ColorResourceBarrier);

            ImGui::TableNextColumn();
            AddResourceBarrier("Depth", &config->DepthResourceBarrier);

            ImGui::TableNextColumn();
            AddResourceBarrier("Motion", &config->MVResourceBarrier);

            ImGui::TableNextColumn();
            AddResourceBarrier("Exposure", &config->ExposureResourceBarrier);

            ImGui::TableNextColumn();
            AddResourceBarrier("Mask", &config->MaskResourceBarrier);

            ImGui::TableNextColumn();
            AddResourceBarrier("Output", &config->OutputResourceBarrier);

            ImGui::EndTable();
        }
    }

    // HOTFIXES -----------------------------
    if (ScopedCard::Shows("root_signatures") && state.api == DX12)
    {
        ScopedCard card { "Root Signatures" };

        if (ImGui::BeginTable("rootSignatures", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextColumn();
            ConfigCheckbox("Restore Compute Root Signature", config->RestoreComputeSignature);

            ImGui::TableNextColumn();
            ConfigCheckbox("Restore Graphic Root Signature", config->RestoreGraphicSignature);

            ImGui::EndTable();
        }
    }
}

void MenuCommon::RenderLoggingSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    // LOGGING -----------------------------
    SectionTitle("Logging");

    if (config->LogToConsole.value_or_default() || config->LogToFile.value_or_default() ||
        config->LogToNGX.value_or_default())
        spdlog::default_logger()->set_level((spdlog::level::level_enum) config->LogLevel.value_or_default());
    else
        spdlog::default_logger()->set_level(spdlog::level::off);

    if (bool toFile = config->LogToFile.value_or_default(); ImGui::Checkbox("To File", &toFile))
    {
        config->LogToFile = toFile;
        PrepareLogger();
    }

    ImGui::SameLine(0.0f, 6.0f);
    if (bool toConsole = config->LogToConsole.value_or_default(); ImGui::Checkbox("To Console", &toConsole))
    {
        config->LogToConsole = toConsole;
        PrepareLogger();
    }

    ImGui::SameLine(0.0f, 6.0f);
    if (auto SingleFile = config->LogSingleFile.value_or_default(); ImGui::Checkbox("Single File", &SingleFile))
    {
        config->LogSingleFile = SingleFile;
        PrepareLogger();
    }

    const char* logLevels[] = { "Trace", "Debug", "Information", "Warning", "Error" };
    const char* selectedLevel = logLevels[std::clamp(config->LogLevel.value_or_default(), 0, 4)];

    if (ImGui::BeginCombo("Log Level", selectedLevel))
    {
        for (int n = 0; n < 5; n++)
        {
            if (ImGui::Selectable(logLevels[n], (config->LogLevel.value_or_default() == n)))
            {
                config->LogLevel = n;
                spdlog::default_logger()->set_level((spdlog::level::level_enum) config->LogLevel.value_or_default());
            }
        }

        ImGui::EndCombo();
    }
}

void MenuCommon::RenderThemeSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    // THEME -----------------------------
    ImGui::Spacing();
    if (auto ch = ScopedCollapsingHeader("Menu Theme and Color"); ch.IsHeaderOpen())
    {
        ScopedIndent indent {};
        ImGui::Spacing();

        bool lightTheme = config->LightTheme.value_or_default();

        static constexpr std::pair<const char*, ImVec4> presets[] = {
            { "Blue", { 0.00f, 0.40f, 0.77f, 1.0f } },   { "Teal", { 0.00f, 1.00f, 0.91f, 1.0f } },
            { "Gray", { 0.54f, 0.54f, 0.54f, 1.0f } },   { "Yellow", { 1.00f, 0.89f, 0.00f, 1.0f } },
            { "Green", { 0.25f, 1.00f, 0.00f, 1.0f } },  { "Red", { 1.00f, 0.00f, 0.00f, 1.0f } },
            { "Orange", { 1.00f, 0.52f, 0.00f, 1.0f } }, { "Purple", { 0.576f, 0.00f, 1.00f, 1.0f } },
        };

        // Row of clickable swatches, same presets for the accent and the background
        auto presetSwatches = [&](const char* id, auto& r, auto& g, auto& b)
        {
            const float size = ImGui::GetFrameHeight();

            ImGui::PushID(id);
            for (const auto& [name, color] : presets)
            {
                if (name != presets[0].first)
                    ImGui::SameLine(0.0f, 4.0f);

                if (ImGui::ColorButton(name, toneMapColor(color), ImGuiColorEditFlags_NoTooltip, ImVec2(size, size)))
                {
                    r = color.x;
                    g = color.y;
                    b = color.z;
                    ApplyThemeStyle();
                }

                ShowTooltip(name);
            }
            ImGui::PopID();
        };

        if (ImGui::Checkbox("Light Theme", &lightTheme))
        {
            config->LightTheme = lightTheme;
            ApplyThemeStyle();
        }

        SectionTitle("Accent Colour");

        presetSwatches("accent", config->MenuAccentColorR, config->MenuAccentColorG, config->MenuAccentColorB);

        float accentColor[3] = { config->MenuAccentColorR.value_or_default(),
                                 config->MenuAccentColorG.value_or_default(),
                                 config->MenuAccentColorB.value_or_default() };

        if (ImGui::ColorEdit3("Custom Accent Color", accentColor))
        {
            config->MenuAccentColorR = accentColor[0];
            config->MenuAccentColorG = accentColor[1];
            config->MenuAccentColorB = accentColor[2];
            ApplyThemeStyle();
        }

        ImGui::Spacing();

        if (ImGui::Button("Reset Accent Color"))
        {
            config->MenuAccentColorR.reset();
            config->MenuAccentColorG.reset();
            config->MenuAccentColorB.reset();
            ApplyThemeStyle();
        }

        ImGui::Spacing();

        SectionTitle("Background Colour");

        presetSwatches("bg", config->MenuBGColorR, config->MenuBGColorG, config->MenuBGColorB);

        float bgColor[3] = { config->MenuBGColorR.value_or_default(), config->MenuBGColorG.value_or_default(),
                             config->MenuBGColorB.value_or_default() };

        if (ImGui::ColorEdit3("Custom BG Colour", bgColor))
        {
            config->MenuBGColorR = bgColor[0];
            config->MenuBGColorG = bgColor[1];
            config->MenuBGColorB = bgColor[2];
            ApplyThemeStyle();
        }

        ImGui::Spacing();

        auto alpha = config->MenuBGColorA.value_or_default();
        if (ImGui::SliderFloat("Background Alpha", &alpha, 0.0f, 1.0f))
        {
            config->MenuBGColorA = alpha;
            ApplyThemeStyle();
        }

        auto rounding = config->MenuRounding.value_or_default();
        if (ImGui::SliderFloat("Corner Rounding", &rounding, 0.0f, 16.0f, rounding < 0.5f ? "Square" : "%.0f px"))
        {
            config->MenuRounding = rounding;
            lastMenuScale = 0.0f; // Rescales the style with this rounding
        }

        if (_bgBlurTexture != ImTextureID_Invalid)
        {
            ConfigCheckbox("Background Blur", config->MenuBlur,
                           "Blur the game behind the menu\nOnly visible when Background Alpha is below 1");

            ImGui::BeginDisabled(!config->MenuBlur.value_or_default());

            auto blurStrength = config->MenuBlurStrength.value_or_default();
            if (ImGui::SliderFloat("Blur Strength", &blurStrength, 0.0f, 4.0f, "%.2f"))
                config->MenuBlurStrength = blurStrength;

            ImGui::EndDisabled();
        }

        ImGui::Spacing();

        if (ImGui::Button("Reset BG Colour"))
        {
            config->MenuBGColorR.reset();
            config->MenuBGColorG.reset();
            config->MenuBGColorB.reset();
            config->MenuBGColorA.reset();
            ApplyThemeStyle();
        }

        ImGui::Spacing();
    }
}

void MenuCommon::RenderFpsOverlaySettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    // FPS OVERLAY -----------------------------
    SectionTitle("FPS Overlay");
    {
        ScopedID sectionId { "FPS Overlay" };

        bool fpsEnabled = config->ShowFps.value_or_default();
        if (ImGui::Checkbox("FPS Overlay Enabled", &fpsEnabled))
            config->ShowFps = fpsEnabled;

        ImGui::SameLine(0.0f, 6.0f);

        bool fpsHorizontal = config->FpsOverlayHorizontal.value_or_default();
        if (ImGui::Checkbox("Horizontal", &fpsHorizontal))
            config->FpsOverlayHorizontal = fpsHorizontal;

        const char* fpsPosition[] = { "Top Left",   "Top Right",     "Bottom Left", "Bottom Right",
                                      "Top Center", "Bottom Center", "Custom" };
        const char* selectedPosition = fpsPosition[config->FpsOverlayPosition.value_or_default()];

        if (ImGui::BeginCombo("Overlay Position", selectedPosition))
        {
            for (int n = 0; n < std::size(fpsPosition); n++)
            {
                if (ImGui::Selectable(fpsPosition[n], (config->FpsOverlayPosition.value_or_default() == n)))
                    config->FpsOverlayPosition = (FpsOverlayPos) n;
            }

            ImGui::EndCombo();
        }

        if (config->FpsOverlayPosition.value_or_default() == FpsOverlayPos_Custom)
        {
            float posX = config->FpsOverlayPosX.value_or_default();
            if (ImGui::SliderFloat("Horizontal Position", &posX, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                config->FpsOverlayPosX = posX;

            float posY = config->FpsOverlayPosY.value_or_default();
            if (ImGui::SliderFloat("Vertical Position", &posY, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                config->FpsOverlayPosY = posY;
        }

        const char* fpsType[] = {
            "Just FPS", "Simple", "Detailed", "Detailed + Graph", "Full", "Full + Graph", "Low latency timings",
            "Custom", "Latency + Graphs"
        };
        static_assert(std::size(fpsType) == FpsOverlay_COUNT);
        const auto currentType = config->FpsOverlayType.value_or_default();

        if (ImGui::BeginCombo("Overlay Type", fpsType[currentType]))
        {
            for (int n = 0; n < std::size(fpsType); n++)
            {
                if (ImGui::Selectable(fpsType[n], currentType == n))
                {
                    // Custom starts from the preset's rows the first time
                    if (n == FpsOverlay_Custom && currentType != FpsOverlay_Custom &&
                        !config->FpsOverlayRows.has_value())
                    {
                        SetOverlayRows(OverlayRows(currentType));
                        config->FpsOverlayFpsRowType = OverlayFpsRow(currentType);
                    }

                    config->FpsOverlayType = (FpsOverlay) n;
                }
            }

            ImGui::EndCombo();
        }
        ShowTooltip("Presets of the rows, Custom shows the ones chosen in Rows.\n"
                    "The Overlay Cycle key switches between them.");

        // 0 is the menu's scale, then 0.5 to 3.0 in 0.1 steps
        int currentIndex = config->FpsScale.has_value()
                               ? std::clamp((int) std::lround(config->FpsScale.value() * 10.0f) - 4, 1, 26)
                               : 0;
        auto scaleText = currentIndex == 0 ? StrFmt("Same as menu (%.1f)", ctx.menuResScale)
                                           : StrFmt("%.1f", 0.4f + currentIndex / 10.0f);

        if (ImGui::SliderInt("Scale", &currentIndex, 0, 26, scaleText.c_str(), ImGuiSliderFlags_ClampOnInput))
        {
            if (currentIndex == 0)
                config->FpsScale.reset();
            else
                config->FpsScale = 0.4f + currentIndex / 10.0f;
        }
        ShowTooltip("Size of the FPS overlay, independent from the menu scale unless set to Same as menu");

        auto optionCheckbox = [&](const char* label, CustomOptional<bool>& setting, const char* tip)
        {
            bool value = setting.value_or_default();
            if (ImGui::Checkbox(label, &value))
                setting = value;

            ShowTooltip(tip);
        };

        auto statusText = [](const std::string& text)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        };

        // Which rows are shown and their order, from top to bottom (left to right when horizontal)
        if (ImGui::TreeNode("Rows"))
        {
            const bool custom = currentType == FpsOverlay_Custom;
            auto rows = OverlayRows(currentType);
            bool rowsChanged = false;

            if (!custom)
            {
                statusText(StrFmt("The rows of %s, set Overlay Type to Custom to change them.", fpsType[currentType]));
            }

            ImGui::BeginDisabled(!custom);

            if (ImGui::BeginTable("overlayRows", 2, ImGuiTableFlags_SizingFixedFit))
            {
                ImGui::TableSetupColumn("Order");
                ImGui::TableSetupColumn("Row", ImGuiTableColumnFlags_WidthStretch);

                // Drawn as they were at the frame's start, a click changes one row
                const auto shownRows = rows;

                for (size_t i = 0; i < shownRows.size(); i++)
                {
                    const int row = shownRows[i].row;
                    ScopedID rowId { overlayRowKeys[row] };

                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();

                    ImGui::BeginDisabled(i == 0);
                    if (ImGui::ArrowButton("##Up", ImGuiDir_Up))
                    {
                        std::swap(rows[i], rows[i - 1]);
                        rowsChanged = true;
                    }
                    ImGui::EndDisabled();

                    ImGui::SameLine(0.0f, 2.0f);

                    ImGui::BeginDisabled(i + 1 == shownRows.size());
                    if (ImGui::ArrowButton("##Down", ImGuiDir_Down))
                    {
                        std::swap(rows[i], rows[i + 1]);
                        rowsChanged = true;
                    }
                    ImGui::EndDisabled();

                    ImGui::TableNextColumn();

                    // A click here means no row moved this frame
                    bool rowOn = shownRows[i].shown;
                    if (ImGui::Checkbox(overlayRowNames[row], &rowOn))
                    {
                        rows[i].shown = rowOn;
                        rowsChanged = true;
                    }

                    ShowTooltip(overlayRowTips[row]);
                }

                ImGui::EndTable();
            }

            if (rowsChanged)
                SetOverlayRows(rows);

            const char* fpsRowTypes[] = { "Just FPS", "With Frame Time", "With Average FPS" };
            static_assert(std::size(fpsRowTypes) == FpsOverlayFpsRow_COUNT);

            int fpsRowType = OverlayFpsRow(currentType);
            if (ImGui::Combo("FPS Row", &fpsRowType, fpsRowTypes, IM_ARRAYSIZE(fpsRowTypes)))
                config->FpsOverlayFpsRowType = (FpsOverlayFpsRow) fpsRowType;

            ShowTooltip("Just the number, or with the API, frame time or average FPS, frame generation and upscaler");

            ImGui::EndDisabled();

            ImGui::BeginDisabled(custom);
            optionCheckbox("Upscale Ratio in Presets", config->FpsOverlayShowRatio,
                           "The Upscale Ratio row in the presets from Simple on, Custom has it in its rows");
            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 6.0f);

            optionCheckbox("Hide Averages", config->FpsOverlayHideAverages,
                           "Only the current values, without the averages of FPS, frame time and upscaler time");

            ImGui::Spacing();

            // -1 is the default spacing
            float rowSpacing = config->FpsOverlayRowSpacing.value_or(-1.0f);
            if (ImGui::SliderFloat("Row Spacing", &rowSpacing, -1.0f, 32.0f,
                                   config->FpsOverlayRowSpacing.has_value() ? "%.0f px" : "Default",
                                   ImGuiSliderFlags_AlwaysClamp))
            {
                if (rowSpacing < -0.5f)
                    config->FpsOverlayRowSpacing.reset();
                else
                    config->FpsOverlayRowSpacing = std::round(std::max(rowSpacing, 0.0f));
            }

            if (ImGui::Button(custom ? "Reset Rows & Spacing" : "Reset Spacing"))
            {
                if (custom)
                {
                    config->FpsOverlayRows.reset();
                    config->FpsOverlayFpsRowType.reset();
                }

                config->FpsOverlayRowSpacing.reset();
            }

            if (custom)
                ShowTooltip("Custom's rows back to the ones of Full + Graph");

            ImGui::TreePop();
        }

        if (ImGui::TreeNode("Appearance"))
        {
            auto scaleSlider = [&](const char* label, CustomOptional<float>& setting)
            {
                float value = setting.value_or_default();
                if (ImGui::SliderFloat(label, &value, 0.5f, 2.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp))
                    setting = value;
            };

            // Ready made looks, as the text of a settings code: what a preset doesn't list goes back to the default
            SectionTitle("Presets");

            struct OverlayPreset
            {
                const char* name;
                const char* tip;
                const char* settings;
            };

            static const OverlayPreset presets[] = {
                { "Default", "OptiScaler's overlay: every row with the graphs, grey labels with a shadow", "" },
                { "Classic", "OptiScaler's earlier overlay: just the FPS in white, no shadow",
                  "LabelColor=0xFFFFFF;Shadow=0;Rounding=2" },
                { "Afterburner", "As MSI Afterburner: Unispace Bold, orange labels, outlined, no background",
                  "OverlaysUseTheme=false;Type=3;CompactLabels=true;Font=unispace bd.ttf;Alpha=0;Rounding=0;"
                  "LabelColor=0xFF9C00;ValueColor=0xFFFFFF;GraphColor=0xFF9C00;Shadow=2;ShadowStrength=0.5;"
                  "ShadowColor=0x000000;UpdateInterval=500" },
                { "Strip", "A strip at the top center: Bahnschrift, FPS and upscaler time in orange on a dark panel",
                  "Pos=4;Type=7;Horizontal=true;Rows=fps,-upscale,-frametime,-frametimegraph,upscaler,"
                  "-upscalergraph,-lowlatency;FpsRow=2;UpdateInterval=250;Alpha=0.35;Font=bahnschrift.ttf;"
                  "LetterSpacing=0.5;LabelScale=0.85;ValueScale=1.1;LabelColor=0xFFFFFF;ValueColor=0xFF9A00;"
                  "GraphColor=0x00E5FF;BGColor=0x0A0F14;Rounding=10;HideAverages=true" },
                { "Lemon zest",
                  "A winning submission from user Voodoo: a top center strip in Unispace Bold, lime values",
                  "Pos=4;Type=7;Horizontal=true;Rows=upscale,-frametime,-frametimegraph,fps,upscaler,"
                  "-upscalergraph,-lowlatency;FpsRow=1;Alpha=0.12;Font=unispace bd.ttf;ValueColor=0xC9DF21;"
                  "ShadowStrength=0.59;ShadowColor=0x866767;Rounding=7;HideAverages=true" },
            };

            const float presetCount = static_cast<float>(std::size(presets));
            const float buttonWidth =
                (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * (presetCount - 1.0f)) /
                presetCount;

            for (size_t i = 0; i < std::size(presets); i++)
            {
                if (i > 0)
                    ImGui::SameLine();

                if (ImGui::Button(presets[i].name, ImVec2(buttonWidth, 0.0f)))
                    config->ApplyOverlaySettings(presets[i].settings);

                ShowTooltip(presets[i].tip);
            }

            SectionTitle("Layout");

            optionCheckbox("Compact Labels", config->FpsOverlayCompactLabels,
                           "Shorter labels for a narrower overlay: UPS, FT, UT");

            float fpsAlpha = config->FpsOverlayAlpha.value_or_default();
            if (ImGui::SliderFloat("Background Alpha", &fpsAlpha, 0.0f, 1.0f, "%.2f"))
                config->FpsOverlayAlpha = fpsAlpha;

            float graphHeight = config->FpsOverlayGraphHeight.value_or_default();
            if (ImGui::SliderFloat("Graph Height", &graphHeight, 0.5f, 3.0f, "%.1fx", ImGuiSliderFlags_AlwaysClamp))
                config->FpsOverlayGraphHeight = graphHeight;

            float rounding = config->FpsOverlayRounding.value_or_default();
            if (ImGui::SliderFloat("Corner Rounding", &rounding, 0.0f, 16.0f, rounding < 0.5f ? "Square" : "%.0f px",
                                   ImGuiSliderFlags_AlwaysClamp))
            {
                config->FpsOverlayRounding = std::round(rounding);
            }

            SectionTitle("Text");

            // Checked once, not every frame: fonts this Windows doesn't have aren't offered
            static const std::vector<bool> overlayFontExists = []()
            {
                std::vector<bool> exists;
                exists.reserve(IM_ARRAYSIZE(overlayFonts));
                for (const auto& [name, file] : overlayFonts)
                    exists.push_back(std::filesystem::exists(OverlayFontPath(file)));
                return exists;
            }();

            auto fontName = config->FpsOverlayFont.value_or("");
            std::string selectedFont = fontName.empty() ? "Menu font" : fontName;

            for (const auto& [name, file] : overlayFonts)
            {
                if (_stricmp(file, fontName.c_str()) == 0)
                    selectedFont = name;
            }

            if (ImGui::BeginCombo("Font", selectedFont.c_str()))
            {
                if (ImGui::Selectable("Menu font", fontName.empty()))
                    config->FpsOverlayFont.reset();

                for (size_t i = 0; i < IM_ARRAYSIZE(overlayFonts); ++i)
                {
                    if (!overlayFontExists[i])
                        continue;

                    const auto& [name, file] = overlayFonts[i];
                    if (ImGui::Selectable(name, _stricmp(file, fontName.c_str()) == 0))
                        config->FpsOverlayFont = std::string(file);
                }

                ImGui::EndCombo();
            }
            ShowTooltip("Choose a Windows system font or enter any custom .ttf/.otf file below");

            char customFontBuf[260] {};
            std::snprintf(customFontBuf, sizeof(customFontBuf), "%s", fontName.c_str());
            if (ImGui::InputText("Custom Font File", customFontBuf, sizeof(customFontBuf),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
            {
                std::string entered(customFontBuf);
                if (entered.empty())
                    config->FpsOverlayFont.reset();
                else
                    config->FpsOverlayFont = entered;
            }
            ShowTooltip("A file in C:\\Windows\\Fonts or a full path, Enter applies it");

            // 7, below the range, is the menu's font size
            float fontSizeValue = config->FpsOverlayFontSize.value_or(7.0f);
            if (ImGui::SliderFloat("Font Size", &fontSizeValue, 7.0f, 48.0f,
                                   config->FpsOverlayFontSize.has_value() ? "%.0f px" : "Menu font size",
                                   ImGuiSliderFlags_AlwaysClamp))
            {
                if (fontSizeValue < 8.0f)
                    config->FpsOverlayFontSize.reset();
                else
                    config->FpsOverlayFontSize = std::round(fontSizeValue);
            }
            ShowTooltip("Before the overlay's scale, the far left is the menu's font size");

            float letterSpacing = config->FpsOverlayLetterSpacing.value_or_default();
            if (ImGui::SliderFloat("Letter Spacing", &letterSpacing, -2.0f, 8.0f, "%.1f px",
                                   ImGuiSliderFlags_AlwaysClamp))
            {
                config->FpsOverlayLetterSpacing = letterSpacing;
            }
            ShowTooltip("Extra horizontal tracking in pixels between characters");

            scaleSlider("Label Size", config->FpsOverlayLabelScale);
            ShowTooltip("Names like FPS: and Avg:");

            scaleSlider("Value Size", config->FpsOverlayValueScale);
            ShowTooltip("The numbers");

            float updateInterval = config->FpsOverlayUpdateInterval.value_or_default();
            if (ImGui::SliderFloat("Update Interval", &updateInterval, 0.0f, 1000.0f,
                                   updateInterval < 1.0f ? "Every frame" : "%.0f ms", ImGuiSliderFlags_AlwaysClamp))
            {
                config->FpsOverlayUpdateInterval = std::round(updateInterval / 10.0f) * 10.0f;
            }
            ShowTooltip("How often FPS and times change, averaged in between. Higher is easier to read.");

            const char* shadowTypes[] = { "Off", "Shadow", "Outline" };
            int shadowType = config->FpsOverlayShadowType.value_or_default();
            if (ImGui::Combo("Text Shadow", &shadowType, shadowTypes, IM_ARRAYSIZE(shadowTypes)))
                config->FpsOverlayShadowType = (FpsOverlayShadow) shadowType;

            ImGui::BeginDisabled(shadowType == FpsOverlayShadow_Off);
            float shadowStrength = config->FpsOverlayShadowStrength.value_or_default();
            if (ImGui::SliderFloat("Shadow Strength", &shadowStrength, 0.0f, 1.0f, "%.2f",
                                   ImGuiSliderFlags_AlwaysClamp))
            {
                config->FpsOverlayShadowStrength = shadowStrength;
            }
            ShowTooltip("Thickness and darkness of the shadow, thickness of the outline");
            ImGui::EndDisabled();

            SectionTitle("Colors");

            // Side by side, an item that doesn't fit goes to the next line
            const float rowRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            bool firstColorItem = true;

            auto colorRowItem = [&](const char* label)
            {
                const auto& style = ImGui::GetStyle();
                const float gap = style.ItemSpacing.x * 2.0f;
                const float width = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(label).x;

                if (!firstColorItem && ImGui::GetItemRectMax().x + gap + width <= rowRight)
                    ImGui::SameLine(0.0f, gap);

                firstColorItem = false;
            };

            auto colorEdit = [&](const char* label, CustomOptional<uint32_t>& setting)
            {
                colorRowItem(label);

                auto color = RgbToColor(setting.value_or_default());
                float rgb[3] = { color.x, color.y, color.z };

                if (ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_NoInputs))
                    setting = ColorToRgb(rgb);
            };

            bool useTheme = config->OverlaysUseTheme.value_or_default();
            if (ImGui::Checkbox("Use Theme", &useTheme))
                config->OverlaysUseTheme = useTheme;

            ShowTooltip("The menu theme's colors for the labels, values, graph and background");

            ImGui::BeginDisabled(useTheme);
            colorEdit("Labels", config->FpsOverlayLabelColor);
            colorEdit("Values", config->FpsOverlayValueColor);
            colorEdit("Graph", config->FpsOverlayGraphColor);
            colorEdit("Background", config->FpsOverlayBGColor);
            ImGui::EndDisabled();

            ImGui::BeginDisabled(shadowType == FpsOverlayShadow_Off);
            colorEdit("Shadow", config->FpsOverlayShadowColor);
            ImGui::EndDisabled();

            ImGui::Spacing();

            if (ImGui::Button("Reset Appearance"))
            {
                config->FpsOverlayCompactLabels.reset();
                config->FpsOverlayFont.reset();
                config->FpsOverlayFontSize.reset();
                config->FpsOverlayLetterSpacing.reset();
                config->FpsOverlayUpdateInterval.reset();
                config->FpsOverlayLabelColor.reset();
                config->FpsOverlayValueColor.reset();
                config->FpsOverlayLabelScale.reset();
                config->FpsOverlayValueScale.reset();
                config->FpsOverlayGraphColor.reset();
                config->FpsOverlayBGColor.reset();
                config->FpsOverlayShadowType.reset();
                config->FpsOverlayShadowStrength.reset();
                config->FpsOverlayShadowColor.reset();
                config->FpsOverlayGraphHeight.reset();
                config->FpsOverlayRounding.reset();
                config->FpsOverlayAlpha.reset();
            }

            ImGui::TreePop();
        }

        // The overlay's settings as a code, kept outside the ini across updates and shared with others
        if (ImGui::TreeNode("Share Settings"))
        {
            static std::string settingsCodeStatus;

            if (ImGui::Button("Copy Code"))
            {
                ImGui::SetClipboardText(config->ExportOverlaySettings().c_str());
                settingsCodeStatus = "Copied to the clipboard";
            }

            ShowTooltip("Copies your overlay settings as a code to keep or share");

            ImGui::SameLine();

            if (ImGui::Button("Paste Code"))
            {
                const char* clipboard = ImGui::GetClipboardText();

                if (clipboard != nullptr && config->ImportOverlaySettings(clipboard))
                    settingsCodeStatus = "Applied, Save Settings to keep it";
                else
                    settingsCodeStatus = "No FPS overlay code in the clipboard";
            }

            ShowTooltip("Applies a copied code. Settings it doesn't list go back to their defaults.");

            if (!settingsCodeStatus.empty())
                statusText(settingsCodeStatus);

            ImGui::TreePop();
        }
    }
}

void MenuCommon::RenderUpscalerInputsSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    // UPSCALER INPUTS -----------------------------
    SectionTitle("Upscaler Inputs");
    {
        ScopedID sectionId { "Upscaler Inputs" };

        // Values when the menu was first drawn, enabling and pattern matching apply on next launch
        static const bool startFsr2 = config->EnableFsr2Inputs.value_or_default();
        static const bool startFsr3 = config->EnableFsr3Inputs.value_or_default();
        static const bool startFfx = config->EnableFfxInputs.value_or_default();
        static const bool startFsr2Pattern = config->Fsr2Pattern.value_or_default();
        static const bool startFsr3Pattern = config->Fsr3Pattern.value_or_default();

        if (ImGui::BeginTable("upscalerInputs", 4, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableSetupColumn("Enable", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Pattern", ImGuiTableColumnFlags_WidthStretch, 1.0f);

            ImGui::TableNextRow();
            for (int i = 0; i < 4; i++)
            {
                ImGui::TableSetColumnIndex(i);
                ImGui::TextDisabled("%s", ImGui::TableGetColumnName(i));

                if (i == 1)
                    ShowTooltip("Hook the inputs of this API, needed before they can be used");
                else if (i == 2)
                    ShowTooltip("Take the upscaler inputs from this API");
                else if (i == 3)
                    ShowTooltip("Find the inputs by pattern matching");
            }

            auto row = [&](const char* name, auto& enable, auto& use, auto pattern)
            {
                ScopedID rowId { name };

                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(name);

                ImGui::TableNextColumn();
                ConfigCheckbox("##enable", enable, "Hook the inputs of this API", true);

                ImGui::BeginDisabled(!enable.value_or_default());

                ImGui::TableNextColumn();
                ConfigCheckbox("##use", use, "Take the upscaler inputs from this API");

                ImGui::TableNextColumn();
                if constexpr (!std::is_null_pointer_v<decltype(pattern)>)
                    ConfigCheckbox("##pattern", *pattern, "Find the inputs by pattern matching", true);

                ImGui::EndDisabled();
            };

            row("FSR2", config->EnableFsr2Inputs, config->UseFsr2Inputs, &config->Fsr2Pattern);
            row("FSR3", config->EnableFsr3Inputs, config->UseFsr3Inputs, &config->Fsr3Pattern);
            row("FFX", config->EnableFfxInputs, config->UseFfxInputs, nullptr);

            ImGui::EndTable();
        }

        const bool restartNeeded = startFsr2 != config->EnableFsr2Inputs.value_or_default() ||
                                   startFsr3 != config->EnableFsr3Inputs.value_or_default() ||
                                   startFfx != config->EnableFfxInputs.value_or_default() ||
                                   startFsr2Pattern != config->Fsr2Pattern.value_or_default() ||
                                   startFsr3Pattern != config->Fsr3Pattern.value_or_default();

        if (restartNeeded)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, StatusWarn());
            ImGui::TextWrapped("Save Settings and restart the game for Enable and Pattern changes to apply");
            ImGui::PopStyleColor();
        }
    }
}

void MenuCommon::RenderVsyncSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    // If running D3D on DXVK/vkd3d-proton, let the user choose between Vulkan present mode (default) and DXGI V-Sync
    const bool showVulkanPresentMode =
        state.swapchainApi == Vulkan || (state.dxgiOnVulkan && config->VsyncThroughVulkan.value_or_default());

    if (state.dxgiOnVulkan && state.swapchainApi != Vulkan)
    {
        bool throughVk = config->VsyncThroughVulkan.value_or_default();
        if (ImGui::Checkbox("V-Sync Through Vulkan (DXVK/vkd3d-proton)", &throughVk))
            config->VsyncThroughVulkan = throughVk;
        ShowTooltip("When enabled, overrides the underlying Vulkan swapchain present mode live.\n"
                    "Disable to use DXGI ForceVsync / Sync Interval instead.");
    }

    // DX11 & DX12 -----------------------------
    if (!showVulkanPresentMode)
    {
        // V-SYNC -----------------------------
        SectionTitle("V-Sync Settings");
        {
            ScopedID sectionId { "V-Sync Settings" };

            auto OverrideVsync = config->OverrideVsync.value_or_default();
            {
                if (ImGui::Checkbox("Override Vsync", &OverrideVsync))
                {
                    config->OverrideVsync = OverrideVsync;
                    LOG_DEBUG("Enabled OverrideVsync: {}", OverrideVsync);
                }
                ShowTooltip("Force override the game's V-Sync settings.\n\n"
                            "Useful for example when XeFG is locked to V-sync\n"
                            "frame cap despite toggling Vsync off (e.g. Nioh 3)\n\n"
                            "After changing, please Save Settings and restart.");
            }

            auto forceVsyncOn = config->ForceVsync.has_value() && config->ForceVsync.value();
            auto forceVsyncOff = config->ForceVsync.has_value() && !config->ForceVsync.value();
            bool vsyncChanged = false;

            if (ImGui::Checkbox("V-Sync On", &forceVsyncOn))
            {
                if (forceVsyncOn)
                {
                    config->ForceVsync = true;
                    vsyncChanged = true;
                }
                else
                {
                    config->ForceVsync.reset();
                    vsyncChanged = true;
                }
            }
            ImGui::SameLine(0.0f, 16.0f);

            if (ImGui::Checkbox("V-Sync Off", &forceVsyncOff))
            {
                if (forceVsyncOff)
                {
                    config->ForceVsync = false;
                    vsyncChanged = true;
                }
                else
                {
                    config->ForceVsync.reset();
                    vsyncChanged = true;
                }
            }
            ImGui::SameLine(0.0f, 16.0f);

            ImGui::BeginDisabled(!forceVsyncOn);

            ImGui::PushItemWidth(50.0f * menuResScale);

            auto vsyncBuf = StrFmt("%d", config->VsyncInterval.value_or_default());
            if (ImGui::BeginCombo("Sync Int.", vsyncBuf.c_str()))
            {
                if (ImGui::Selectable("0", config->VsyncInterval.value_or_default() == 0))
                {
                    config->VsyncInterval = 0;
                    vsyncChanged = true;
                }

                if (ImGui::Selectable("1", config->VsyncInterval.value_or_default() == 1))
                {
                    config->VsyncInterval = 1;
                    vsyncChanged = true;
                }

                if (ImGui::Selectable("2", config->VsyncInterval.value_or_default() == 2))
                {
                    config->VsyncInterval = 2;
                    vsyncChanged = true;
                }

                if (ImGui::Selectable("3", config->VsyncInterval.value_or_default() == 3))
                {
                    config->VsyncInterval = 3;
                    vsyncChanged = true;
                }

                ImGui::EndCombo();
            }
            ImGui::PopItemWidth();

            ShowTooltip("Controls the DXGI Present sync interval, which determines how\n"
                        "the swap chain waits for vertical refresh.\n\n"
                        "0  = Present immediately, no VSync wait.\n"
                        "1  = Sync to every refresh, normal VSync.\n"
                        "2+ = Present every N refreshes, reducing effective frame rate.\n\n"
                        "Higher values can reduce tearing but may increase latency and cap FPS.\n"
                        "For most games, use 0 for lowest latency or 1 for normal VSync.");

            ImGui::EndDisabled();
            ImGui::SameLine(0.0f, 16.0f);

            if (ImGui::Button("Reset##10"))
            {
                config->ForceVsync.reset();
                vsyncChanged = true;
            }

            ShowTooltip("Force V-Sync On/Off & Sync Interval options");

            if (vsyncChanged && state.activeFgOutput == FGOutput::XeFG && state.currentFG != nullptr)
            {
                // To prevent XeLL issues
                LOG_DEBUG("V-Sync change detected, forcing XeFG reset");
                state.WAR_xefgRequestFGToggle = true;
            }
        }
    }
    else
    {
        SectionTitle("V-Sync Settings");
        {
            ScopedID sectionId { "V-Sync Settings" };

            const auto& forced = config->VulkanPresentMode;
            const char* preview = forced.has_value() ? VulkanHooks::PresentModeName(forced.value()) : "Game's";
            bool changed = false;

            if (ImGui::BeginCombo("Present Mode", preview))
            {
                if (ImGui::Selectable("Game's", !forced.has_value()))
                {
                    config->VulkanPresentMode.reset();
                    changed = true;
                }

                for (uint32_t i = 0; i < std::size(VulkanHooks::PresentModes); i++)
                {
                    const auto& entry = VulkanHooks::PresentModes[i];

                    if ((state.vkPresentModeMask & (1u << i)) == 0)
                        continue;

                    if (ImGui::Selectable(entry.name, forced.has_value() && forced.value() == entry.mode))
                    {
                        config->VulkanPresentMode = (int) entry.mode;
                        changed = true;
                    }
                }

                ImGui::EndCombo();
            }

            ShowTooltip("Overrides the game's Vulkan present mode, the game recreates its swapchain to apply it.\n\n"
                        "Immediate: no V-Sync, tears.\n"
                        "Mailbox: no tearing, newest frame replaces the queued one.\n"
                        "FIFO: V-Sync.\n"
                        "FIFO Relaxed: V-Sync, tears when below the refresh rate.\n"
                        "FIFO Latest Ready: V-Sync, shows the newest ready frame at each refresh.\n\n"
                        "Mailbox and FIFO Latest Ready can drop generated frames above the refresh rate.\n"
                        "Only modes the display supports are listed.");

            if (state.vkGamePresentMode >= 0)
                ImGui::Text("Game's present mode: %s", VulkanHooks::PresentModeName(state.vkGamePresentMode));

            if (changed)
                state.vkPresentModeChanged = true;
        }
    }
}

void MenuCommon::RenderApiAndTextureSettings(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    // DX11 & DX12 -----------------------------
    if (state.swapchainApi != Vulkan)
    {
        // MIPMAP BIAS & Anisotropy -----------------------------
        if (ScopedCard::Shows("mipmap"))
        {
            ScopedCard card { "Mipmap Bias" };
            ScopedID sectionId { "Mipmap Bias" };
            if (config->MipmapBiasOverride.has_value() && _mipBias == 0.0f)
                _mipBias = config->MipmapBiasOverride.value();

            ImGui::SliderFloat("Mipmap Bias##2", &_mipBias, -15.0f, 15.0f, "%.6f");
            ShowTooltip("Can help with blurry textures in broken games\n"
                        "Negative values will make textures sharper\n"
                        "Positive values will make textures more blurry\n\n"
                        "Has a small performance impact");

            ImGui::BeginDisabled(!config->MipmapBiasOverride.has_value());
            {
                ImGui::BeginDisabled(config->MipmapBiasScaleOverride.has_value() &&
                                     config->MipmapBiasScaleOverride.value());
                {
                    bool mbFixed = config->MipmapBiasFixedOverride.value_or_default();
                    if (ImGui::Checkbox("MB Fixed Override", &mbFixed))
                    {
                        config->MipmapBiasScaleOverride.reset();
                        config->MipmapBiasFixedOverride = mbFixed;
                    }

                    ShowTooltip("Apply same override value to all textures");
                }
                ImGui::EndDisabled();

                ImGui::SameLine(0.0f, 6.0f);

                ImGui::BeginDisabled(config->MipmapBiasFixedOverride.has_value() &&
                                     config->MipmapBiasFixedOverride.value());
                {
                    bool mbScale = config->MipmapBiasScaleOverride.value_or_default();
                    if (ImGui::Checkbox("MB Scale Override", &mbScale))
                    {
                        config->MipmapBiasFixedOverride.reset();
                        config->MipmapBiasScaleOverride = mbScale;
                    }

                    ShowTooltip("Apply override value as scale multiplier\n"
                                "When using scale mode, please use positive\n"
                                "override values to increase sharpness!");
                }
                ImGui::EndDisabled();

                bool mbAll = config->MipmapBiasOverrideAll.value_or_default();
                if (ImGui::Checkbox("MB Override All Textures", &mbAll))
                    config->MipmapBiasOverrideAll = mbAll;

                ShowTooltip("Override all textures mipmap values\n"
                            "Normally OptiScaler only overrides\n"
                            "below zero mipmap values!");
            }
            ImGui::EndDisabled();

            ImGui::BeginDisabled(config->MipmapBiasOverride.has_value() &&
                                 config->MipmapBiasOverride.value() == _mipBias);
            {
                if (ImGui::Button("Set"))
                {
                    config->MipmapBiasOverride = _mipBias;
                    state.lastMipBias = 100.0f;
                    state.lastMipBiasMax = -100.0f;
                }
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 6.0f);

            ImGui::BeginDisabled(!config->MipmapBiasOverride.has_value());
            {
                if (ImGui::Button("Reset"))
                {
                    config->MipmapBiasOverride.reset();
                    _mipBias = 0.0f;
                    state.lastMipBias = 100.0f;
                    state.lastMipBiasMax = -100.0f;
                }
            }
            ImGui::EndDisabled();

            if (currentFeature != nullptr && !currentFeature->IsFrozen())
            {
                ImGui::SameLine(0.0f, 6.0f);

                if (ImGui::Button("Calculate Mipmap Bias"))
                    _showMipmapCalcWindow = true;
            }

            if (config->MipmapBiasOverride.has_value())
            {
                if (config->MipmapBiasFixedOverride.value_or_default())
                {
                    ImGui::Text("Current : %.3f / %.3f, Target: %.3f", state.lastMipBias, state.lastMipBiasMax,
                                config->MipmapBiasOverride.value());
                }
                else if (config->MipmapBiasScaleOverride.value_or_default())
                {
                    ImGui::Text("Current : %.3f / %.3f, Target: Base * %.3f", state.lastMipBias, state.lastMipBiasMax,
                                config->MipmapBiasOverride.value());
                }
                else
                {
                    ImGui::Text("Current : %.3f / %.3f, Target: Base + %.3f", state.lastMipBias, state.lastMipBiasMax,
                                config->MipmapBiasOverride.value());
                }
            }
            else
            {
                ImGui::Text("Current : %.3f / %.3f", state.lastMipBias, state.lastMipBiasMax);
            }

            ImGui::Text("Will be applied after RESOLUTION/PRESET change !!!");
        }

        if (ScopedCard::Shows("anisotropy"))
        {
            ScopedCard card { "Anisotropic Filtering" };
            ScopedID sectionId { "Anisotropic Filtering" };
            ImGui::PushItemWidth(65.0f * menuResScale);

            auto selectedAF =
                config->AnisotropyOverride.has_value() ? std::to_string(config->AnisotropyOverride.value()) : "Auto";
            if (ImGui::BeginCombo("Force Anisotropic Filtering", selectedAF.c_str()))
            {
                if (ImGui::Selectable("Auto", !config->AnisotropyOverride.has_value()))
                    config->AnisotropyOverride.reset();

                if (ImGui::Selectable("1", config->AnisotropyOverride.value_or(0) == 1))
                    config->AnisotropyOverride = 1;

                if (ImGui::Selectable("2", config->AnisotropyOverride.value_or(0) == 2))
                    config->AnisotropyOverride = 2;

                if (ImGui::Selectable("4", config->AnisotropyOverride.value_or(0) == 4))
                    config->AnisotropyOverride = 4;

                if (ImGui::Selectable("8", config->AnisotropyOverride.value_or(0) == 8))
                    config->AnisotropyOverride = 8;

                if (ImGui::Selectable("16", config->AnisotropyOverride.value_or(0) == 16))
                    config->AnisotropyOverride = 16;

                ImGui::EndCombo();
            }

            ImGui::PopItemWidth();

            bool afComp = config->AnisotropyModifyComp.value_or_default();
            if (ImGui::Checkbox("Modify Compare", &afComp))
                config->AnisotropyModifyComp = afComp;

            ShowTooltip("Update comparison filters");

            ImGui::SameLine(0.0f, 6.0f);

            bool afMinMax = config->AnisotropyModifyMinMax.value_or_default();
            if (ImGui::Checkbox("Modify Min/Max", &afMinMax))
                config->AnisotropyModifyMinMax = afMinMax;

            ShowTooltip("Update min/max filters");

            bool afSkipPoint = config->AnisotropySkipPointFilter.value_or_default();
            if (ImGui::Checkbox("Skip Point Filters", &afSkipPoint))
                config->AnisotropySkipPointFilter = afSkipPoint;

            ShowTooltip("Skip updating of point filters");

            ImGui::Text("Will might be applied after RESOLUTION/PRESET change !!!");
        }
    }
}

void MenuCommon::RenderKeybindSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    SectionTitle("Keybinds");
    {
        ScopedID sectionId { "Keybinds" };

        ImGui::Text("Key combinations are currently NOT supported!");
        ImGui::Text("Escape to cancel, Backspace to unbind");
        ImGui::Spacing();

        static auto menu = Keybind("Menu", 10);
        static auto fpsOverlay = Keybind("FPS Overlay", 11);
        static auto fpsOverlayCycle = Keybind("FPS Overlay Cycle", 12);
        static auto fgEnable = Keybind("Frame Generation", 13);

        menu.Render(config->ShortcutKey);
        fpsOverlay.Render(config->FpsShortcutKey);
        fpsOverlayCycle.Render(config->FpsCycleShortcutKey);
        fgEnable.Render(config->FGShortcutKey);
    }
}

void MenuCommon::RenderMenuScaleSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;
    auto& menuResScale = ctx.menuResScale;

    SectionTitle("Menu");

    ImGui::PushItemWidth(100.0f * menuResScale);

    auto autoText = config->MenuScale.has_value() ? "Auto" : StrFmt("Auto (%3.1f)", menuResScale);
    // clang-format off
    const char* uiScales[] = { autoText.c_str(), "0.5", "0.6", "0.7", "0.8", "0.9", "1.0", "1.1",
                               "1.2", "1.3", "1.4", "1.5", "1.6", "1.7", "1.8", "1.9", "2.0" };
    // clang-format on

    const char* selectedScaleName = uiScales[_selectedScale];

    if (ImGui::BeginCombo("Menu Scale", selectedScaleName))
    {
        for (int n = 0; n < std::size(uiScales); n++)
        {
            if (ImGui::Selectable(uiScales[n], (_selectedScale == n)))
            {
                _selectedScale = n;

                if (n == 0)
                    config->MenuScale.reset();
                else
                    config->MenuScale = 0.4f + (float) n / 10.0f;
            }
        }

        ImGui::EndCombo();
    }

    ImGui::PopItemWidth();
}

static const char* ApiName(API api)
{
    if (api == DX11)
        return "D3D11";

    if (api == DX12)
        return "D3D12";

    if (api == Vulkan)
        return "Vulkan";

    return "Unknown";
}

// Set by the DLSS inputs, before an upscaler is created the swapchain shows it
static API GameApi(const State& state)
{
    if (state.api != NotSelected)
        return state.api;

    if (state.swapchainInteropApi == SwapchainInteropApi::Dx11wDx12)
        return DX11;

    return state.swapchainApi;
}

// Filled dot for on / found, hollow dot for off / missing. Goes into the next table cell
static void StatusFlag(const char* label, bool on, bool warnWhenOn = false)
{
    ImGui::TableNextColumn();

    const float lineHeight = ImGui::GetTextLineHeight();
    const float radius = lineHeight * 0.28f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 center(pos.x + lineHeight * 0.5f, pos.y + lineHeight * 0.5f);
    auto drawList = ImGui::GetWindowDrawList();

    if (on)
        drawList->AddCircleFilled(center, radius, ImGui::GetColorU32(warnWhenOn ? StatusWarn() : StatusOk()));
    else
        drawList->AddCircle(center, radius, ImGui::GetColorU32(ImGuiCol_TextDisabled), 0, 1.5f);

    ImGui::Dummy(ImVec2(lineHeight, lineHeight));
    ImGui::SameLine(0.0f, 0.0f);

    if (on)
        ImGui::TextUnformatted(label);
    else
        ImGui::TextDisabled("%s", label);
}

// Which libraries and GPU features were found. Used by the Status tab and when no upscaler is available
void MenuCommon::RenderDetectedInfo(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto& primaryGpu = *ctx.primaryGpu;

    if (!ScopedCard::Shows("status_detected"))
        return;

    ScopedCard card { "Detected" };

    if (ImGui::BeginTable("statusDetected", 4, ImGuiTableFlags_SizingStretchProp))
    {
        StatusFlag("nvngx.dll", state.nvngxExists);
        StatusFlag("nvngx_dlss", state.NVNGX_DLSS_Path.has_value());
        StatusFlag("nvngx_dlssd", state.NVNGX_DLSSD_Path.has_value());
        StatusFlag("nvngx replacement", state.nvngxReplacement.has_value());
        StatusFlag("libxess", state.libxessExists || XeSSProxy::Module() != nullptr);
        StatusFlag("FSR hooks", state.fsrHooks);
        StatusFlag("FFX 3.1", FfxApiProxy::Dx12Module() != nullptr);
        StatusFlag("FFX SR", FfxApiProxy::Dx12Module_SR() != nullptr);
        StatusFlag("FFX FG", FfxApiProxy::Dx12Module_FG() != nullptr);
        StatusFlag("FFX Vk", FfxApiProxy::VkModule() != nullptr);
        StatusFlag("FFX Vk SR", FfxApiProxy::VkModule_SR() != nullptr);
        StatusFlag("FFX Vk FG", FfxApiProxy::VkModule_FG() != nullptr);
        StatusFlag("OptiPatcher", state.isOptiPatcherSucceed);
        StatusFlag("Linux", state.isRunningOnLinux);
        StatusFlag("DLSS capable GPU", primaryGpu.dlssCapable);
        StatusFlag("FSR4 capable GPU", primaryGpu.fsr4Support != FSR4Support::None, IsFsr4Int8(primaryGpu.fsr4Support));

        ImGui::EndTable();
    }
}

// Same dense look as the Status tab
void MenuCommon::RenderDetectedCard(RenderMenuContext& ctx)
{
    const auto& style = ImGui::GetStyle();

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, style.ItemSpacing.y * 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(style.CellPadding.x, 1.0f * ctx.menuResScale));

    RenderDetectedInfo(ctx);

    ImGui::PopStyleVar(2);
}

void MenuCommon::RenderStatusInfo(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;
    auto& primaryGpu = *ctx.primaryGpu;

    const bool active = currentFeature != nullptr && !currentFeature->IsFrozen();

    // Dense on purpose, the whole page is meant to fit in a single screenshot
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                        ImVec2(ImGui::GetStyle().ItemSpacing.x, ImGui::GetStyle().ItemSpacing.y * 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ImGui::GetStyle().CellPadding.x, 1.0f * menuResScale));

    // Label and value, two pairs per row
    auto pair = [&](const char* label, const std::string& value, bool dim = false)
    {
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", label);

        ImGui::TableNextColumn();
        if (dim)
            ImGui::TextDisabled("%s", value.c_str());
        else
            ImGui::TextUnformatted(value.c_str());
    };

    auto flag = [](const char* label, bool on, bool warnWhenOn = false) { StatusFlag(label, on, warnWhenOn); };

    auto setupPairs = []()
    {
        ImGui::TableSetupColumn("##l1", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("##v1", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("##l2", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("##v2", ImGuiTableColumnFlags_WidthStretch, 1.1f);
    };

    // SYSTEM -----------------------------
    if (ScopedCard::Shows("status_system"))
    {
        ScopedCard card { "System" };

        // Long values get the whole row
        if (ImGui::BeginTable("statusSystem", 2, ImGuiTableFlags_SizingFixedFit))
        {
            ImGui::TableSetupColumn("##label");
            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);

            auto row = [&](const char* label, const std::string& value)
            {
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", label);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(value.c_str());
            };

            row("GPU", primaryGpu.name);
            row("Game", state.gameExe + (state.gameName.empty() ? "" : " (" + state.gameName + ")"));

            if (state.detectedQuirks.size() > 0)
            {
                std::string quirks;
                for (const auto& quirk : state.detectedQuirks)
                    quirks += quirks.empty() ? quirk : ", " + quirk;

                ImGui::TableNextColumn();
                ImGui::TextDisabled("Quirks");
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", quirks.c_str());
            }

            const auto asiPlugins = ListedAsiPlugins(state);
            if (asiPlugins.size() > 0)
            {
                std::string asi;
                for (const auto& name : asiPlugins)
                    asi += asi.empty() ? name : ", " + name;
                ImGui::TableNextColumn();
                ImGui::TextDisabled("ASI");
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", asi.c_str());
            }

            ImGui::EndTable();
        }

        std::string ratioOverride = "Off";
        if (config->UpscaleRatioOverrideEnabled.value_or_default())
            ratioOverride = StrFmt("All %.2f", config->UpscaleRatioOverrideValue.value_or_default());
        else if (config->QualityRatioOverrideEnabled.value_or_default())
            ratioOverride = "Per preset";

        if (ImGui::BeginTable("statusRuntime", 4, ImGuiTableFlags_SizingStretchProp))
        {
            setupPairs();

            pair("API", StrFmt("%s%s", ApiName(GameApi(state)),
                               IdentifyGpu::gameUsesDxvk()          ? " (DXVK)"
                               : IdentifyGpu::gameUsesVkd3dProton() ? " (VKD3D)"
                                                                    : ""));
            pair("Swapchain", ApiName(state.swapchainApi));
            pair("Input", ApiUpscalerInputName(state.currentInputApiName));

            if (active)
            {
                pair("Upscaler", NameWithVersion(currentFeature) +
                                     ((currentFeature->IsWithDx12() && state.api != DX12) ? " w/Dx12" : ""));
                pair("Render", StrFmt("%dx%d", currentFeature->RenderWidth(), currentFeature->RenderHeight()));
                pair("Output", StrFmt("%dx%d (%.2fx)", currentFeature->TargetWidth(), currentFeature->TargetHeight(),
                                      (float) currentFeature->TargetWidth() / (float) currentFeature->RenderWidth()));
                pair("Display", StrFmt("%dx%d (%.2fx)", currentFeature->DisplayWidth(), currentFeature->DisplayHeight(),
                                       (float) currentFeature->DisplayWidth() / (float) currentFeature->RenderWidth()));
                pair("Frames", std::to_string(currentFeature->FrameCount()));
            }
            else
            {
                pair("Upscaler", "None", true);
                pair("Render", "-", true);
                pair("Output", "-", true);
                pair("Display", "-", true);
                pair("Frames", "-", true);
            }

            auto fgInput = state.activeFgInput;
            if (fgInput != FGInput::NoFG)
                pair("FG Input", EnumToCode(fgInput));
            else
                pair("FG Input", "Off", true);

            auto fgOutput = state.activeFgOutput;
            if (fgOutput != FGOutput::NoFG)
                pair("FG Output", EnumToCode(fgOutput));
            else
                pair("FG Output", "Off", true);

            pair("Ratio override", ratioOverride, ratioOverride == "Off");
            pair("Mipmap bias",
                 config->MipmapBiasOverride.has_value() ? StrFmt("%.3f", config->MipmapBiasOverride.value()) : "Off",
                 !config->MipmapBiasOverride.has_value());
            pair("Anisotropy",
                 config->AnisotropyOverride.has_value() ? std::to_string(config->AnisotropyOverride.value()) : "Auto",
                 !config->AnisotropyOverride.has_value());

            ImGui::EndTable();
        }
    }

    // DETECTED -----------------------------
    RenderDetectedInfo(ctx);

    // HOOKS AND CONFIG -----------------------------
    if (ScopedCard::Shows("status_hooks"))
    {
        ScopedCard card { "Hooks" };

        if (ImGui::BeginTable("statusConfig", 4, ImGuiTableFlags_SizingStretchSame))
        {
            flag("DXGI spoofing", config->DxgiSpoofing.value_or_default());
            flag("VLK spoofing", config->VulkanSpoofing.value_or_default());
            flag("VLK ext. spoofing", config->VulkanExtensionSpoofing.value_or_default());
            flag("Ntdll hooks", config->UseNtdllHooks.value_or_default());
            flag("Disable overlays", config->DisableOverlays.value_or_default(), true);
            flag("ASI plugins", config->LoadAsiPlugins.value_or_default());
            flag("Precomp. shaders", config->UsePrecompiledShaders.value_or_default());
            flag("Extended limits", config->ExtendedLimits.value_or_default(), true);
            flag("DRS min override", config->DrsMinOverrideEnabled.value_or_default());
            flag("DRS max override", config->DrsMaxOverrideEnabled.value_or_default());
            flag("Compute root sig.", config->RestoreComputeSignature.value_or_default());
            flag("Graphic root sig.", config->RestoreGraphicSignature.value_or_default());

            ImGui::EndTable();
        }

        // Only shown when something was overridden
        std::string barriers;
        auto addBarrier = [&](const char* name, bool set)
        {
            if (!set)
                return;

            barriers += barriers.empty() ? name : std::string(", ") + name;
        };
        addBarrier("Color", config->ColorResourceBarrier.has_value());
        addBarrier("Depth", config->DepthResourceBarrier.has_value());
        addBarrier("Motion", config->MVResourceBarrier.has_value());
        addBarrier("Exposure", config->ExposureResourceBarrier.has_value());
        addBarrier("Mask", config->MaskResourceBarrier.has_value());
        addBarrier("Output", config->OutputResourceBarrier.has_value());

        if (!barriers.empty())
        {
            ImGui::TextDisabled("Barriers overridden");
            ImGui::SameLine();
            ImGui::TextUnformatted(barriers.c_str());
        }
    }

    // INIT FLAGS -----------------------------
    if (ScopedCard::Shows("status_init") && active)
    {
        ScopedCard card { "Init Flags" };

        if (ImGui::BeginTable("statusInit", 4, ImGuiTableFlags_SizingStretchSame))
        {
            flag("Auto exposure", currentFeature->AutoExposure());
            flag("Depth inverted", currentFeature->DepthInverted());
            flag("HDR", currentFeature->IsHdr());
            flag("Display res. MV", !currentFeature->LowResMV());
            flag("Jitter cancel.", currentFeature->JitteredMV());
            flag("Dynamic res.", currentFeature->DynamicResolution());
            flag("Output scaling", config->OutputScalingEnabled.value_or_default());
            flag("Sharp. override", config->OverrideSharpness.value_or_default());
            flag("V-Sync override", config->OverrideVsync.value_or_default());

            ImGui::EndTable();
        }
    }

    ImGui::PopStyleVar(2);
}

static bool IsUpscalerActive(IFeature* feature) { return feature != nullptr && !feature->IsFrozen(); }

static float FooterPlotHeight() { return ImGui::GetFrameHeight() * 1.0f; }

// Everything RenderMainMenuFooter draws, every item is followed by the item spacing
static float FooterHeight()
{
    const auto& style = ImGui::GetStyle();

    return 1.0f + style.ItemSpacing.y * 5.0f + ImGui::GetTextLineHeight() + FooterPlotHeight() +
           ImGui::GetFrameHeight();
}

// CUSTOM TAB -----------------------------
struct MenuCommon::MenuBox
{
    const char* id;   // Saved to the config
    const char* tab;  // Label of the tab it belongs to
    const char* name; // Shown in the Custom tab picker
    void (*draw)(RenderMenuContext&);
    // Function that draws several boxes, ScopedCard::Shows(id) selects the one to draw
    void (*source)(RenderMenuContext&) = nullptr;
    bool pinnable = true;
};

// Every box of every tab in the order they are drawn
const MenuCommon::MenuBox* MenuCommon::GetMenuBoxes(size_t& count)
{
    // clang-format off
    static const MenuBox boxes[] = {
        { "upscaler", "Upscaling", "Upscalers",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderActiveUpscalerSettings); } },
        { "sharpness", "Upscaling", "Sharpness",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderActiveImageSettings); } },
        { "upscale_ratio", "Upscaling", "Upscale Ratio Override",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderUpscaleRatioSettings); } },
        { "output_scaling", "Upscaling", "Output Scaling",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderOutputScalingSettings); } },
        { "shader_times", "Upscaling", "Per shader GPU times",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderShaderTimes); } },
        { "magnifier", "Upscaling", "Magnifier",
          [](RenderMenuContext& c) { if (IsUpscalerActive(c.currentFeature)) RenderCard(c, RenderMagnifierSettings); } },

        { "fg_selection", "Frame Gen", "Frame Generation", [](RenderMenuContext& c) { RenderCard(c, RenderFrameGenerationSelection); } },
        { "fg_fsrfg", "Frame Gen", "FSR FG Settings", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_xefg", "Frame Gen", "XeFG Settings", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_dlssg", "Frame Gen", "DLSSG Settings", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_reprojection", "Frame Gen", "Reprojection Settings", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_optifg", "Frame Gen", "OptiFG Settings", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_nvngx", "Frame Gen", "Nvngx FG replacement", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_fsrfg_inputs", "Frame Gen", "FSR-FG Inputs", nullptr, RenderFrameGenerationRuntimeSettings },
        { "fg_sl_inputs", "Frame Gen", "Streamline FG Inputs", nullptr, RenderFrameGenerationRuntimeSettings },

        { "framerate", "Latency", "Framerate", [](RenderMenuContext& c) { RenderCard(c, RenderFramerateSettings); } },
        { "low_latency", "Latency", "Low Latency", [](RenderMenuContext& c) { RenderCard(c, RenderLowLatencySettings); } },
        { "vsync", "Latency", "V-Sync", [](RenderMenuContext& c) { RenderCard(c, RenderVsyncSettings); } },

        { "mipmap", "Textures", "Mipmap Bias", nullptr, RenderApiAndTextureSettings },
        { "anisotropy", "Textures", "Anisotropic Filtering", nullptr, RenderApiAndTextureSettings },

        { "init_flags", "Compatibility", "Init Flags", [](RenderMenuContext& c) { RenderCard(c, RenderInitFlagsSettings); } },
        { "fsr_common", "Compatibility", "FSR Common Settings", [](RenderMenuContext& c) { RenderCard(c, RenderFsrCommonSettings); } },
        { "upscaler_inputs", "Compatibility", "Upscaler Inputs", [](RenderMenuContext& c) { RenderCard(c, RenderUpscalerInputsSettings); } },
        { "spoofing", "Compatibility", "Spoofing", nullptr, RenderAdvancedSettings },
        { "plugins", "Compatibility", "Startup", nullptr, RenderAdvancedSettings },
        { "shaders_limits", "Compatibility", "Shaders", nullptr, RenderAdvancedSettings },
        { "barriers", "Compatibility", "Resource Barriers", nullptr, RenderAdvancedSettings },
        { "root_signatures", "Compatibility", "Root Signatures", nullptr, RenderAdvancedSettings },

        { "menu_scale", "Menu", "Menu Scale", [](RenderMenuContext& c) { RenderCard(c, RenderMenuScaleSettings); } },
        { "theme", "Menu", "Theme and Color", [](RenderMenuContext& c) { RenderCard(c, RenderThemeSettings); } },
        { "fps_overlay", "Menu", "FPS Overlay", [](RenderMenuContext& c) { RenderCard(c, RenderFpsOverlaySettings); } },
        { "keybinds", "Menu", "Keybinds", [](RenderMenuContext& c) { RenderCard(c, RenderKeybindSettings); } },
        { "custom_tab", "Menu", "Custom Tab", [](RenderMenuContext& c) { RenderCard(c, RenderCustomTabSettings); }, nullptr, false },

        { "active_quirks", "Quirks / ASI", "Active Quirks", nullptr, RenderQuirksSettings },
        { "loaded_asi_plugins", "Quirks / ASI", "Loaded ASI Plugins", nullptr, RenderQuirksSettings },

        { "status_system", "Status", "System", nullptr, RenderStatusInfo },
        { "status_detected", "Status", "Detected", nullptr, RenderStatusInfo },
        { "status_hooks", "Status", "Hooks", nullptr, RenderStatusInfo },
        { "status_init", "Status", "Init Flags (active)", nullptr, RenderStatusInfo },
        { "logging", "Status", "Logging", [](RenderMenuContext& c) { RenderCard(c, RenderLoggingSettings); } },
    };
    // clang-format on

    count = std::size(boxes);
    return boxes;
}

// Draws a single box, even when it's one of many drawn by the same function
void MenuCommon::RenderMenuBox(RenderMenuContext& ctx, const MenuBox& box)
{
    if (box.draw != nullptr)
    {
        box.draw(ctx);
        return;
    }

    ScopedCard::SetFilter(box.id);
    box.source(ctx);
    ScopedCard::SetFilter(nullptr);
}

// Ids are kept in a comma separated list
static bool IsBoxPinned(const std::string& pinned, const char* id)
{
    const size_t length = strlen(id);

    for (size_t pos = pinned.find(id); pos != std::string::npos; pos = pinned.find(id, pos + 1))
    {
        const bool startOk = pos == 0 || pinned[pos - 1] == ',';
        const bool endOk = pos + length == pinned.size() || pinned[pos + length] == ',';

        if (startOk && endOk)
            return true;
    }

    return false;
}

void MenuCommon::RenderCustomTab(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    const std::string pinned = config->CustomTabCards.value_or_default();

    size_t count = 0;
    const MenuBox* boxes = GetMenuBoxes(count);

    bool anyPinned = false;
    const float startY = ImGui::GetCursorPosY();

    for (size_t i = 0; i < count; i++)
    {
        if (!boxes[i].pinnable || !IsBoxPinned(pinned, boxes[i].id))
            continue;

        anyPinned = true;

        ImGui::PushID(boxes[i].id);

        // Explains why the upscaler settings are missing, the Upscaling tab draws it above its boxes
        if (strcmp(boxes[i].id, "upscaler") == 0)
        {
            auto feature = ctx.currentFeature;
            if (feature == nullptr || !feature->IsInited() || feature->IsFrozen())
                RenderCard(ctx, RenderUpscalerStateMessage);
        }

        RenderMenuBox(ctx, boxes[i]);
        ImGui::PopID();
    }

    // Boxes only show up when their feature is in use
    if (!anyPinned)
        ImGui::TextDisabled("Nothing picked yet, choose the boxes in Menu > Custom Tab");
    else if (ImGui::GetCursorPosY() == startY)
        ImGui::TextDisabled("None of the picked boxes are available right now");

    // Hint pinned to the bottom of the tab
    const float hintHeight = ImGui::GetFrameHeight();
    const float gap = ImGui::GetContentRegionAvail().y - hintHeight - ImGui::GetStyle().ItemSpacing.y;
    if (gap > 0.0f)
        ImGui::Dummy(ImVec2(0.0f, gap));
    else
        ImGui::Spacing();

    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    if (ImGui::SmallButton("Customise this tab"))
        requestedMenuTab = "Menu";
    ImGui::PopStyleColor(2);
}

void MenuCommon::RenderCustomTabSettings(RenderMenuContext& ctx)
{
    auto config = ctx.config;

    SectionTitle("Custom Tab");

    ConfigCheckbox("Show Custom tab", config->CustomTabEnabled,
                   "Adds a tab on top of the list that shows only the picked boxes");

    if (!config->CustomTabEnabled.value_or_default())
        return;

    ImGui::Spacing();

    if (auto ch = ScopedCollapsingHeader("Boxes to show"); ch.IsHeaderOpen())
    {
        const std::string pinned = config->CustomTabCards.value_or_default();
        std::string newPinned;
        bool changed = false;

        size_t count = 0;
        const MenuBox* boxes = GetMenuBoxes(count);

        const char* lastTab = nullptr;
        bool tableOpen = false;

        for (size_t i = 0; i < count; i++)
        {
            const MenuBox& box = boxes[i];

            if (!box.pinnable)
                continue;

            if (lastTab == nullptr || strcmp(lastTab, box.tab) != 0)
            {
                if (tableOpen)
                    ImGui::EndTable();

                ImGui::TextDisabled("%s", box.tab);
                tableOpen = ImGui::BeginTable(box.tab, 2, ImGuiTableFlags_SizingStretchSame);
                lastTab = box.tab;
            }

            bool on = IsBoxPinned(pinned, box.id);

            if (tableOpen)
            {
                ImGui::TableNextColumn();

                ImGui::PushID(box.id);
                changed |= ImGui::Checkbox(box.name, &on);
                ImGui::PopID();
            }

            if (on)
            {
                if (!newPinned.empty())
                    newPinned += ',';

                newPinned += box.id;
            }
        }

        if (tableOpen)
            ImGui::EndTable();

        if (changed)
            config->CustomTabCards = newPinned;

        ImGui::Spacing();

        if (ImGui::Button("Reset Custom Tab"))
            config->CustomTabCards.reset();
    }
}

void MenuCommon::RenderQuickStartTab(RenderMenuContext& ctx)
{
    auto config = ctx.config;
    auto& state = ctx.state;
    auto& currentFeature = ctx.currentFeature;

    GnuUi::SectionHeader("Pipeline Status");
    {
        ImGui::Text("Upscaler:");
        ImGui::SameLine(GnuUi::Px(120.0f));
        if (currentFeature == nullptr || !currentFeature->IsInited())
            ImGui::TextDisabled("Inactive / Not initialized");
        else if (currentFeature->IsFrozen())
            ImGui::TextColored(StatusWarn(), "Idle");
        else
        {
            float rw = (float) currentFeature->RenderWidth();
            float ratio = rw > 0.0f ? (float) currentFeature->TargetWidth() / rw : 0.0f;
            ImGui::TextColored(ThemeColor(MenuColor::CheckOn), "%s (%.2fx scale, %ux%u -> %ux%u)",
                               currentFeature->ShortName().c_str(), ratio,
                               currentFeature->RenderWidth(), currentFeature->RenderHeight(),
                               currentFeature->TargetWidth(), currentFeature->TargetHeight());
        }

        ImGui::Text("Frame Gen:");
        ImGui::SameLine(GnuUi::Px(120.0f));
        auto fg = state.CurrentFG();
        if (fg != nullptr && fg->IsActive() && !fg->IsPaused())
        {
            UINT mult = fg->GetInterpolatedFrameCount() + 1;
            ImGui::TextColored(ThemeColor(MenuColor::CheckOn), "%s active (%ux)", fg->Name(), mult);
        }
        else
        {
            ImGui::TextDisabled("Off");
        }

        ImGui::Text("Low Latency:");
        ImGui::SameLine(GnuUi::Px(120.0f));
        if (ReflexHooks::gameIsSendingMarkers())
            ImGui::TextColored(ThemeColor(MenuColor::CheckOn), "Active (Markers detected)");
        else
            ImGui::TextDisabled("Idle");
    }

    GnuUi::SectionHeader("One-Click Presets");
    ImGui::TextDisabled("Apply optimized configurations instantly for your target profile:");
    ImGui::Spacing();

    const char* presetLabels[] = { "Quality", "Balanced", "Performance", "Battery Saver", "Native AA" };
    for (int i = 0; i < 5; ++i)
    {
        if (i > 0)
            ImGui::SameLine();
        if (GnuUi::Button(presetLabels[i]))
        {
            switch (i)
            {
            case 0: // Quality
                config->UpscaleRatioOverrideEnabled = true;
                config->UpscaleRatioOverrideValue = 1.50f;
                config->OverrideSharpness = true;
                config->Sharpness = 0.30f;
                config->SharpnessShader = SharpenShader::RCAS;
                break;
            case 1: // Balanced
                config->UpscaleRatioOverrideEnabled = true;
                config->UpscaleRatioOverrideValue = 1.70f;
                config->OverrideSharpness = true;
                config->Sharpness = 0.35f;
                config->SharpnessShader = SharpenShader::RCAS;
                break;
            case 2: // Performance
                config->UpscaleRatioOverrideEnabled = true;
                config->UpscaleRatioOverrideValue = 2.00f;
                config->OverrideSharpness = true;
                config->Sharpness = 0.45f;
                config->SharpnessShader = SharpenShader::RCAS;
                break;
            case 3: // Battery Saver (Handheld)
                config->UpscaleRatioOverrideEnabled = true;
                config->UpscaleRatioOverrideValue = 1.70f;
                config->OverrideSharpness = true;
                config->Sharpness = 0.35f;
                config->SharpnessShader = SharpenShader::RCAS;
                config->FramerateLimit = 45.0f;
                break;
            case 4: // Native AA
                config->UpscaleRatioOverrideEnabled = true;
                config->UpscaleRatioOverrideValue = 1.00f;
                config->OverrideSharpness = true;
                config->Sharpness = 0.20f;
                config->SharpnessShader = SharpenShader::RCAS;
                break;
            }

            // Every preset but Battery Saver is framerate-agnostic: lift the 45 fps cap a Battery Saver
            // run left behind, it would silently cap every later session
            if (i != 3 && config->FramerateLimit.value_or_default() == 45.0f)
                config->FramerateLimit = 0.0f;

            config->SaveIni();
        }
    }
    ImGui::Spacing();

    GnuUi::SectionHeader("Quick Controls");
    {
        bool showOverlay = config->ShowFps.value_or_default();
        if (GnuUi::Checkbox("Performance Overlay", &showOverlay))
        {
            config->ShowFps = showOverlay;
            config->SaveIni();
        }
        GnuUi::Help("Toggles the in-game HUD telemetry overlay");

        bool overrideSharp = config->OverrideSharpness.value_or_default();
        if (GnuUi::Checkbox("Override Sharpness", &overrideSharp))
        {
            config->OverrideSharpness = overrideSharp;
        }
        if (overrideSharp)
        {
            float sharpness = config->Sharpness.value_or_default();
            if (GnuUi::FillSlider("Sharpness", &sharpness, 0.0f, 1.0f, "%.2f"))
            {
                config->Sharpness = sharpness;
            }
        }
    }
}

void MenuCommon::RenderMainMenuTable(RenderMenuContext& ctx)
{
    const float itemWidth = GnuUi::ControlWidth();
    const float px = MenuCommon::MockPx();

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImFloor(2.0f * px));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, ImFloor(2.0f * px)));
    const bool tabBarOpen = ImGui::BeginTabBar("gnu_main", ImGuiTabBarFlags_None);
    ImGui::PopStyleVar();
    if (!tabBarOpen)
        return;

    ImGuiTabBar* tabBar = ImGui::GetCurrentTabBar();
    const float ruleY = ImFloor(tabBar->BarRect.Max.y + 5.0f * px);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(tabBar->BarRect.Min.x, ruleY), ImVec2(tabBar->BarRect.Max.x, ruleY),
                                        ThemeColorU32(MenuColor::Rule), 1.0f);

    const int requestedTab = pendingMenuTab;
    auto tabFlags = [requestedTab](MenuTab tab)
    { return requestedTab == static_cast<int>(tab) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };

    auto beginTab = [&](const char* label, MenuTab tab)
    {
        const bool wasSelected = tabBar->SelectedTabId == ImGui::GetID(label);
        ImGui::PushStyleColor(ImGuiCol_Text, ThemeColor(wasSelected ? MenuColor::White : MenuColor::Dim));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, ImFloor(2.0f * px)));
        const bool open = ImGui::BeginTabItem(label, nullptr, tabFlags(tab));
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        if (open)
        {
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            const float ulY = mx.y - ImFloor(2.0f * px);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mn.x, ulY),
                                                      ImVec2(mx.x, ulY + ImMax(1.0f, ImFloor(2.0f * px))),
                                                      ThemeColorU32(MenuColor::CheckOn));
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ruleY + ImFloor(12.0f * px)));
        }
        return open;
    };

    if (beginTab("Quick Start", MenuTab::QuickStart))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderQuickStartTab(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Upscaling", MenuTab::Upscaling))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderActiveUpscalerSettings(ctx);
        RenderActiveImageSettings(ctx);
        RenderFsrCommonSettings(ctx);
        RenderUpscaleRatioSettings(ctx);
        RenderOutputScalingSettings(ctx);
        RenderUpscalerInputsSettings(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Frame Gen", MenuTab::FrameGen))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderFrameGenerationSelection(ctx);
        RenderFrameGenerationRuntimeSettings(ctx);
        RenderFramerateSettings(ctx);
        RenderLowLatencySettings(ctx);
        RenderVsyncSettings(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Image", MenuTab::Image))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderActiveImageSettings(ctx);
        RenderApiAndTextureSettings(ctx);
        RenderInitFlagsSettings(ctx);
        RenderMagnifierSettings(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Neural Look", MenuTab::NeuralLook))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderNeuralLookTab(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Interface", MenuTab::Interface))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderFpsOverlaySettings(ctx);
        RenderKeybindSettings(ctx);
        RenderMenuScaleSettings(ctx);
        RenderThemeSettings(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (beginTab("Advanced", MenuTab::Advanced))
    {
        ImGui::PushItemWidth(itemWidth);
        RenderQuirksSettings(ctx);
        RenderAdvancedSettings(ctx);
        RenderLoggingSettings(ctx);
        ImGui::PopItemWidth();
        ImGui::EndTabItem();
    }

    if (requestedTab >= 0 && pendingMenuTab == requestedTab)
        pendingMenuTab = -1;

    ImGui::EndTabBar();
}

void MenuCommon::RenderMainMenuTabs(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;

    using DrawFn = void (*)(RenderMenuContext&);

    struct Tab
    {
        const char* group; // Groups are split by a line in the sidebar
        const char* label;
        DrawFn draw = nullptr;                                     // Drawn above the boxes of the tab
        bool (*visible)(RenderMenuContext&) = nullptr;             // Tab hidden when returned false
        const char* (*displayLabel)(RenderMenuContext&) = nullptr; // Name shown in the sidebar
    };

    // Boxes of a tab come from GetMenuBoxes, by the label of the tab
    // clang-format off
    static const Tab tabs[] = {
        { "main", "Custom", RenderCustomTab },
        { "main", "Upscaling", RenderUpscalerStateMessage },
        { "main", "Frame Gen" },
        { "main", "Latency" },
        { "main", "Neural Look", RenderNeuralLookTab },
        { "system", "Textures", nullptr, [](RenderMenuContext& c) { return c.state.swapchainApi != Vulkan; } },
        { "system", "Compatibility" },
        { "advanced", "Menu" },
        { "advanced", "Quirks", RenderQuirksSettings, [](RenderMenuContext& c) { return QuirksTabVisible(c.state); },
          [](RenderMenuContext& c) { return QuirksTabLabel(c.state); } },
        { "advanced", "Status" },
    };
    // clang-format on

    constexpr int customTab = 0;
    const bool customTabEnabled = config->CustomTabEnabled.value_or_default();

    // Tabs registered by plugins come after the built-in ones
    constexpr int builtinTabCount = (int) std::size(tabs);
    const auto pluginTabs = PluginApi::GetTabs();
    const int tabCount = builtinTabCount + (int) pluginTabs.size();

    auto isTabVisible = [&](int i)
    {
        if (i >= builtinTabCount)
            return true;
        if (i == customTab)
            return customTabEnabled;
        return tabs[i].visible == nullptr || tabs[i].visible(ctx);
    };

    if (requestedMenuTab != nullptr)
    {
        for (int i = 0; i < (int) std::size(tabs); i++)
        {
            if (strcmp(tabs[i].label, requestedMenuTab) == 0)
                selectedMenuTab = i;
        }

        requestedMenuTab = nullptr;
    }

    selectedMenuTab = std::clamp(selectedMenuTab, 0, tabCount - 1);

    // Selected tab can disappear, pick the first one that's visible
    if (!isTabVisible(selectedMenuTab))
    {
        for (int i = 0; i < builtinTabCount; i++)
        {
            if (isTabVisible(i))
            {
                selectedMenuTab = i;
                break;
            }
        }
    }

    const auto& style = ImGui::GetStyle();

    // Space kept free below for the frametime graph and the buttons
    const float footerHeight = FooterHeight();
    const float sidebarWidth = 130.0f * menuResScale;
    const float tabHeight = ImGui::GetFrameHeight() * 1.35f;

    // Sidebar -----------------------------
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginChild("##MenuSidebar", ImVec2(sidebarWidth, -footerHeight),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    {
        const char* lastGroup = nullptr;

        for (int i = 0; i < tabCount; i++)
        {
            if (!isTabVisible(i))
                continue;

            const bool pluginTab = i >= builtinTabCount;
            const char* group = pluginTab ? "PLUGINS" : tabs[i].group;

            if (lastGroup != nullptr && strcmp(lastGroup, group) != 0)
                ImGui::Separator();

            lastGroup = group;

            const bool selected = selectedMenuTab == i;

            ImGui::PushID(i);
            if (ImGui::Selectable("##Tab", selected, 0, ImVec2(0.0f, tabHeight)))
                selectedMenuTab = i;
            ImGui::PopID();

            // Description comes from the plugin, so it isn't used as a format string
            if (pluginTab && !pluginTabs[i - builtinTabCount].description.empty() &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(pluginTabs[i - builtinTabCount].description.c_str());
                ImGui::EndTooltip();
            }

            // Label is drawn manually to center it vertically
            const ImVec2 rectMin = ImGui::GetItemRectMin();
            const ImVec2 rectMax = ImGui::GetItemRectMax();
            auto drawList = ImGui::GetWindowDrawList();

            const char* label = pluginTab                         ? pluginTabs[i - builtinTabCount].name.c_str()
                                : tabs[i].displayLabel != nullptr ? tabs[i].displayLabel(ctx)
                                                                  : tabs[i].label;

            // Long plugin names are cut at the edge of the sidebar
            drawList->PushClipRect(rectMin, rectMax, true);
            drawList->AddText(
                ImVec2(rectMin.x + 6.0f * menuResScale, rectMin.y + (tabHeight - ImGui::GetTextLineHeight()) * 0.5f),
                ImGui::GetColorU32(ImGuiCol_Text), label);
            drawList->PopClipRect();
        }

        // OptiPatcher status only visible when used
        const bool optiPatcher = state.isOptiPatcherSucceed;

        // Compact state of the upscaler and FG pinned to the bottom of the sidebar
        const float statusLines = 3.0f + (optiPatcher ? 1.0f : 0.0f);
        const float statusHeight = 1.0f + ImGui::GetTextLineHeightWithSpacing() * statusLines + style.ItemSpacing.y;
        const float gap = ImGui::GetContentRegionAvail().y - statusHeight - style.ItemSpacing.y;
        if (gap > 0.0f)
            ImGui::Dummy(ImVec2(0.0f, gap));

        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextDisabled("SR");
        ImGui::SameLine(0.0f, 8.0f * menuResScale);
        if (currentFeature == nullptr || !currentFeature->IsInited())
            ImGui::TextDisabled("None");
        else if (currentFeature->IsFrozen())
            ImGui::TextColored(StatusWarn(), "Idle");
        else
        {
            const float renderWidth = (float) currentFeature->RenderWidth();
            const float upscaleRatio = renderWidth > 0.0f ? (float) currentFeature->TargetWidth() / renderWidth : 0.0f;

            ImGui::TextColored(StatusOk(), "%s (%.2f)", currentFeature->ShortName().c_str(), upscaleRatio);
        }

        ImGui::TextDisabled("FG");
        ImGui::SameLine(0.0f, 8.0f * menuResScale);
        auto fg = state.CurrentFG();

        // Nvngx replacements don't use currentFG, have to use the DLSSG state detected from the game
        const FGNvngxReplacement activeNvngxFg = state.activeFgNvngx;

        if (activeNvngxFg != FGNvngxReplacement::None)
        {
            const char* nvngxName = activeNvngxFg == FGNvngxReplacement::Nukems   ? "Nukems"
                                    : activeNvngxFg == FGNvngxReplacement::Arturs ? "Enabler"
                                    : activeNvngxFg == FGNvngxReplacement::FFX    ? "FFX"
                                    : activeNvngxFg == FGNvngxReplacement::Custom ? state.activeFgNvngxCustom.c_str()
                                                                                  : "Combo";
            const int detectedCount = state.dlssgDetectedInterpolationCount;

            if (detectedCount <= 0)
            {
                ImGui::TextDisabled("Off");
            }

            else
            {
                const bool unsupported = detectedCount > Nvngx_FG::getMaxFakeFramesCount();
                ImGui::TextColored(unsupported ? StatusWarn() : StatusOk(), "%s %dx", nvngxName, detectedCount + 1);
            }
        }

        else if (fg != nullptr && fg->IsActive() && !fg->IsPaused())
        {
            const UINT multiplier = fg->GetInterpolatedFrameCount() + 1;

            // XeFG already has multiplier in name when MFG detected
            std::string fgName = fg->Name();
            const std::string multiplierSuffix = StrFmt(" %ux", multiplier);
            if (fgName.ends_with(multiplierSuffix))
                fgName.erase(fgName.size() - multiplierSuffix.size());

            ImGui::TextColored(StatusOk(), "%s %ux", fgName.c_str(), multiplier);
        }
        else
            ImGui::TextDisabled("Off");

        const bool spoofing = config->DxgiSpoofing.value_or_default();
        ImGui::TextDisabled("Spoof");
        ImGui::SameLine(0.0f, 8.0f * menuResScale);
        if (spoofing)
            ImGui::TextColored(StatusOk(), "Yes");
        else
            ImGui::TextDisabled("No");

        if (optiPatcher)
        {
            ImGui::TextDisabled("OP");
            ImGui::SameLine(0.0f, 8.0f * menuResScale);
            ImGui::TextColored(StatusOk(), "Yes");
        }
    }

    ImGui::EndChild();

    ImGui::SameLine();

    // Scrollable content of the tab -----------------------------
    ImGui::BeginChild("##MenuContent", ImVec2(0.0f, -footerHeight), ImGuiChildFlags_NavFlattened,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (selectedMenuTab >= builtinTabCount)
    {
        // Own ID per tab, so every tab remembers its scroll position
        ImGui::PushID(selectedMenuTab);
        ImGui::BeginChild("##MenuTabBody", ImVec2(0.0f, 0.0f));

        PluginApi::DrawTab(selectedMenuTab - builtinTabCount, menuResScale, toneMapColor);

        ImGui::EndChild();
        ImGui::PopID();
    }
    else
    {
        const Tab& tab = tabs[selectedMenuTab];

        // Own ID per tab, so every tab remembers its scroll position
        ImGui::PushID(selectedMenuTab);
        ImGui::BeginChild("##MenuTabBody", ImVec2(0.0f, 0.0f));

        if (tab.draw != nullptr)
            tab.draw(ctx);

        size_t boxCount = 0;
        const MenuBox* boxes = GetMenuBoxes(boxCount);
        DrawFn lastSource = nullptr;

        for (size_t i = 0; i < boxCount; i++)
        {
            if (strcmp(boxes[i].tab, tab.label) != 0)
                continue;

            // A function with several boxes is drawn once for all of them
            if (boxes[i].draw == nullptr)
            {
                if (boxes[i].source != lastSource)
                    boxes[i].source(ctx);
            }
            else
            {
                boxes[i].draw(ctx);
            }

            lastSource = boxes[i].source;
        }

        ImGui::EndChild();
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void MenuCommon::PlotLinesWithRange(const char* label, float (*values_getter)(void* data, int idx), void* data,
                                    int values_count, int values_offset, const char* overlay_text, ImVec2 graph_size,
                                    float padding)
{
    float v_min = FLT_MAX;
    float v_max = -FLT_MAX;
    for (int i = 0; i < plotWidth; i++)
    {
        const float v = values_getter(data, i);
        if (v != v) // Ignore NaN values
            continue;
        v_min = ImMin(v_min, v);
        v_max = ImMax(v_max, v);
    }

    ImGui::PlotEx(ImGuiPlotType_Lines, label, values_getter, data, values_count, values_offset, overlay_text, v_min,
                  v_max, graph_size);

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Range: %.2f ms - %.2f ms", v_min, v_max);
}

void MenuCommon::RenderFrameTimeGraph(RenderMenuContext& ctx)
{
    auto& frameTime = ctx.frameTime;
    auto& frameRate = ctx.frameRate;
    auto& menuResScale = ctx.menuResScale;
    auto& averageFrameTime = ctx.averageFrameTime;

    ImGui::Text("Frametime: %.2fms / %.1ffps (avg: %.1ffps)", frameTime, frameRate, 1000.f / averageFrameTime);

    PlotLinesWithRange(
        "##FrameTime",
        [](void* rb, int idx) -> float { return static_cast<RingBuffer<float, plotWidth>*>(rb)->At(idx); },
        &gFrameTimes, plotWidth, 0, nullptr, ImVec2(0.0f, FooterPlotHeight()), 4.0f * menuResScale);
}

void MenuCommon::RenderUpscalerTimeGraph(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto& currentFeature = ctx.currentFeature;
    auto& menuResScale = ctx.menuResScale;
    auto& averageUpscalerFT = ctx.averageUpscalerFT;

    if (!IsUpscalerActive(currentFeature))
        return;

    ImGui::Text("Upscaler GPU time: %.2fms (avg: %.2fms)", state.upscaleTimes.back(), averageUpscalerFT);

    PlotLinesWithRange(
        "##UpscalerTime",
        [](void* rb, int idx) -> float { return static_cast<RingBuffer<float, plotWidth>*>(rb)->At(idx); },
        &gUpscalerTimes, plotWidth, 0, nullptr, ImVec2(0.0f, FooterPlotHeight()), 4.0f * menuResScale);
}

void MenuCommon::RenderMainMenuFooter(RenderMenuContext& ctx)
{
    ImGui::Separator();
    ImGui::Spacing();

    // Placed by hand instead of using a table or SameLine. Both of them carry the text baseline of the
    // first graph over to the second one, which made it sit a few pixels lower
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float graphWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
    const ImVec2 startPos = ImGui::GetCursorPos();

    ImGui::PushItemWidth(graphWidth);

    RenderFrameTimeGraph(ctx);
    const float endY = ImGui::GetCursorPosY();

    // The indent is needed because the cursor goes back to the left edge after every item
    ImGui::SetCursorPosY(startPos.y);
    ImGui::Indent(graphWidth + spacing);
    RenderUpscalerTimeGraph(ctx);
    ImGui::Unindent(graphWidth + spacing);

    ImGui::PopItemWidth();

    ImGui::SetCursorPosY(endY);

    RenderMainMenuBottomBar(ctx);
}

void MenuCommon::RenderShaderTimes(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto& currentFeature = ctx.currentFeature;

    if (!IsUpscalerActive(currentFeature) || state.detailedGpuTimes.empty())
        return;

    SectionTitle("Per shader GPU times");

    if (ImGui::BeginTable("ShaderTimes", 2, ImGuiTableFlags_SizingFixedSame))
    {
        bool hasExtra = false;

        for (auto& [name, time, includedInUpscalerTime] : state.detailedGpuTimes)
        {
            if (!includedInUpscalerTime)
            {
                hasExtra = true;
                continue;
            }

            auto formattedTime = StrFmt("%7.2f ms", time);

            ImGui::TableNextColumn();
            ImGui::Text("%s", name.c_str());

            ImGui::TableNextColumn();
            ImGui::Text("%s", formattedTime.c_str());
        }

        if (hasExtra)
        {
            ImGui::TableNextRow();
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("Extra shaders:");
            ImGui::TableNextColumn();
            ImGui::TextDisabled("");
            for (auto& [name, time, includedInUpscalerTime] : state.detailedGpuTimes)
            {
                if (includedInUpscalerTime)
                    continue;

                auto formattedTime = StrFmt("%7.2f ms", time);

                ImGui::TableNextColumn();
                ImGui::Text("%s", name.c_str());

                ImGui::TableNextColumn();
                ImGui::Text("%s", formattedTime.c_str());
            }
        }

        ImGui::EndTable();
    }
}

void MenuCommon::RenderMainMenuBottomBar(RenderMenuContext& ctx)
{
    auto config = ctx.config;
    auto& io = ctx.io;

    // BOTTOM LINE ---------------
    if (ImGui::Button("GNU-Upscaler"))
    {
        auto pIO = &ImGui::GetPlatformIO();
        auto ctx = ImGui::GetCurrentContext();
        pIO->Platform_OpenInShellFn(ctx, "https://github.com/not1cyyy/GNU-Upscaler");
    }
    ShowTooltip("GNU-Upscaler documentation, source, and updates");

    ImGui::SameLine();

    const auto saveLabel = "Save Settings";
    const auto closeLabel = "Close";

    auto& style = ImGui::GetStyle();
    float rightButtonsWidth = ImGui::CalcTextSize(saveLabel, nullptr, true).x +
                              ImGui::CalcTextSize(closeLabel, nullptr, true).x + style.FramePadding.x * 4.0f + 6.0f;

    float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - rightButtonsWidth);

    if (ImGui::Button(saveLabel))
        config->SaveIni();

    ImGui::SameLine(0.0f, 6.0f);

    if (ImGui::Button(closeLabel))
    {
        _isVisible = false;
        hasGamepad = (io.BackendFlags | ImGuiBackendFlags_HasGamepad) > 0;
        io.BackendFlags &= 30;
        io.ConfigFlags = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoKeyboard;

        _showMipmapCalcWindow = false;
        _showHudlessWindow = false;
        io.MouseDrawCursor = false;
        io.WantCaptureKeyboard = false;
        io.WantCaptureMouse = false;
    }
}

void MenuCommon::RenderMipmapBiasWindow(RenderMenuContext& ctx, ImGuiWindowFlags flags)
{
    auto config = ctx.config;
    auto& io = ctx.io;
    auto& currentFeature = ctx.currentFeature;

    // Metrics window (for debug)
    // ImGui::ShowMetricsWindow();

    // Mipmap calculation window
    if (_showMipmapCalcWindow && currentFeature != nullptr && !currentFeature->IsFrozen() && currentFeature->IsInited())
    {
        auto posX = (io.DisplaySize.x - 450.0f) / 2.0f;
        auto posY = (io.DisplaySize.y - 200.0f) / 2.0f;

        ImGui::SetNextWindowPos(ImVec2 { posX, posY }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2 { 450.0f, 200.0f }, ImGuiCond_FirstUseEver);

        if (_displayWidth == 0)
        {
            if (config->OutputScalingEnabled.value_or_default())
            {
                _displayWidth = static_cast<uint32_t>(currentFeature->DisplayWidth() *
                                                      config->OutputScalingMultiplier.value_or_default());
            }
            else
            {
                _displayWidth = currentFeature->DisplayWidth();
            }

            _renderWidth = static_cast<uint32_t>(_displayWidth / 3.0f);
            _mipmapUpscalerQuality = 0;
            _mipmapUpscalerRatio = 3.0f;
            _mipBiasCalculated = log2((float) _renderWidth / (float) _displayWidth);
        }

        if (ImGui::Begin("Mipmap Bias", nullptr, flags))
        {
            if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow))
                ImGui::SetWindowFocus();

            if (ImGui::InputScalar("Display Width", ImGuiDataType_U32, &_displayWidth, NULL, NULL, "%u"))
            {
                if (_displayWidth <= 0)
                {
                    if (config->OutputScalingEnabled.value_or_default())
                    {
                        _displayWidth = static_cast<uint32_t>(currentFeature->DisplayWidth() *
                                                              config->OutputScalingMultiplier.value_or_default());
                    }
                    else
                    {
                        _displayWidth = currentFeature->DisplayWidth();
                    }
                }

                _renderWidth = static_cast<uint32_t>(_displayWidth / _mipmapUpscalerRatio);
                _mipBiasCalculated = log2((float) _renderWidth / (float) _displayWidth);
            }

            const char* q[] = { "Ultra Performance", "Performance", "Balanced", "Quality", "Ultra Quality", "DLAA" };
            float fr[] = { 3.0f, 2.0f, 1.7f, 1.5f, 1.3f, 1.0f };
            auto configQ = _mipmapUpscalerQuality;

            const char* selectedQ = q[configQ];

            ImGui::BeginDisabled(config->UpscaleRatioOverrideEnabled.value_or_default());

            if (ImGui::BeginCombo("Upscaler Quality", selectedQ))
            {
                for (int n = 0; n < 6; n++)
                {
                    if (ImGui::Selectable(q[n], (_mipmapUpscalerQuality == n)))
                    {
                        _mipmapUpscalerQuality = n;

                        float ov = -1.0f;

                        if (config->QualityRatioOverrideEnabled.value_or_default())
                        {
                            switch (n)
                            {
                            case 0:
                                ov = config->QualityRatio_UltraPerformance.value_or(-1.0f);
                                break;

                            case 1:
                                ov = config->QualityRatio_Performance.value_or(-1.0f);
                                break;

                            case 2:
                                ov = config->QualityRatio_Balanced.value_or(-1.0f);
                                break;

                            case 3:
                                ov = config->QualityRatio_Quality.value_or(-1.0f);
                                break;

                            case 4:
                                ov = config->QualityRatio_UltraQuality.value_or(-1.0f);
                                break;
                            }
                        }

                        if (ov > 0.0f)
                            _mipmapUpscalerRatio = ov;
                        else
                            _mipmapUpscalerRatio = fr[n];

                        _renderWidth = static_cast<uint32_t>(_displayWidth / _mipmapUpscalerRatio);
                        _mipBiasCalculated = log2((float) _renderWidth / (float) _displayWidth);
                    }
                }

                ImGui::EndCombo();
            }

            ImGui::EndDisabled();

            auto minLimit = config->ExtendedLimits.value_or_default() ? 0.1f : 1.0f;
            auto maxLimit = config->ExtendedLimits.value_or_default() ? 6.0f : 3.0f;
            if (ImGui::SliderFloat("Upscaler Ratio", &_mipmapUpscalerRatio, minLimit, maxLimit, "%.2f"))
            {
                _renderWidth = static_cast<uint32_t>(_displayWidth / _mipmapUpscalerRatio);
                _mipBiasCalculated = log2((float) _renderWidth / (float) _displayWidth);
            }

            if (ImGui::InputScalar("Render Width", ImGuiDataType_U32, &_renderWidth, NULL, NULL, "%u"))
                _mipBiasCalculated = log2((float) _renderWidth / (float) _displayWidth);

            ImGui::SliderFloat("Mipmap Bias", &_mipBiasCalculated, -15.0f, 0.0f, "%.6f");

            // BOTTOM LINE
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::SameLine();
            ImGui::Spacing();

            constexpr float spacing = 6.0f;
            auto textSize = ImGui::CalcTextSize("Use Value");
            textSize += ImGui::CalcTextSize("Close");
            textSize.x += ImGui::GetStyle().FramePadding.x * 5.0f + spacing; // 2 sides * 2 buttons + 1

            float avail = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - textSize.x);

            if (ImGui::Button("Use Value"))
            {
                _mipBias = _mipBiasCalculated;
                _showMipmapCalcWindow = false;
            }

            ImGui::SameLine(0.0f, spacing);

            if (ImGui::Button("Close"))
                _showMipmapCalcWindow = false;

            ImGui::Spacing();
            ImGui::Separator();

            ImGui::End();
        }
    }
}

void MenuCommon::RenderHudlessResourcesWindow(RenderMenuContext& ctx, ImGuiWindowFlags flags)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& io = ctx.io;

    auto fg = state.currentFG;
    if (_showHudlessWindow && config->FGHUDFix.value_or_default() && fg != nullptr && fg->IsActive())
    {
        auto posX = (io.DisplaySize.x - 400.0f) / 2.0f;
        auto posY = (io.DisplaySize.y - 300.0f) / 2.0f;

        ImGui::SetNextWindowPos(ImVec2 { posX, posY }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2 { 400.0f, 300.0f });

        if (ImGui::Begin("HUDless Resources", nullptr, flags))
        {
            if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow))
                ImGui::SetWindowFocus();

            int btnCount = 100;

            if (ImGui::BeginTable("HUDlessTable", 2, ImGuiTableFlags_SizingFixedFit))
            {
                ImGui::TableSetupColumn("##1", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("##2", ImGuiTableColumnFlags_WidthFixed);

                ankerl::unordered_dense::map<void*, CapturedHudlessInfo>::iterator it;

                // Render threads add and remove entries
                std::scoped_lock hudlessLock(state.capturedHudlessesMutex);

                for (it = state.capturedHudlesses.begin(); it != state.capturedHudlesses.end(); it++)
                {
                    ImGui::TableNextRow();

                    ImGui::TableSetColumnIndex(0);

                    ImGui::Text("%08x, %s->%s, Count: %llu, %s", (size_t) it->first,
                                GetSourceString(it->second.captureInfo & 0xFF).c_str(),
                                GetDispatchString(it->second.captureInfo & 0xFF00).c_str(), it->second.usageCount,
                                it->second.enabled ? "Active" : "Passive");

                    ImGui::TableSetColumnIndex(1);

                    btnCount++;
                    std::string text;

                    if (it->second.enabled)
                        text = StrFmt("Disable##%d", btnCount);
                    else
                        text = StrFmt("Enable##%d", btnCount);

                    if (ImGui::Button(text.c_str()))
                    {
                        LOG_DEBUG("HUDless {:X}: {}", (size_t) it->first,
                                  it->second.enabled ? "Disabling" : "Enabling");
                        it->second.enabled = !it->second.enabled;
                    }
                }

                ImGui::EndTable();
            }

            if (ImGui::Button("Clear##4"))
            {
                LOG_DEBUG("Clearing captured HUDless resources");
                state.clearCapturedHudlesses = true;
            }

            ImGui::SameLine(0.0f, 8.0f);

            if (ImGui::Button("Close##4"))
                _showHudlessWindow = false;

            ImGui::End();
        }
    }
}

// API | GPU | Input, above the tabs
static void RenderGameInfoRow(State& state, const GpuInformation& primaryGpu)
{
    // Game name is in the window title
    ScopedCard card;
    std::string line = StrFmt("%s%s | %s | Input: %s", ApiName(GameApi(state)),
                              IdentifyGpu::gameUsesDxvk()          ? " (DXVK)"
                              : IdentifyGpu::gameUsesVkd3dProton() ? " (VKD3D)"
                                                                   : "",
                              primaryGpu.name.c_str(), ApiUpscalerInputName(state.currentInputApiName).c_str());

    const float avail = ImGui::GetContentRegionAvail().x;
    const float textWidth = ImGui::CalcTextSize(line.c_str()).x;
    if (textWidth < avail)
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - textWidth) * 0.5f);
        ImGui::TextUnformatted(line.c_str());
    }
    else
    {
        ImGui::TextWrapped("%s", line.c_str());
    }
}

void MenuCommon::RenderMainMenuWindow(RenderMenuContext& ctx)
{
    auto& state = ctx.state;
    auto config = ctx.config;
    auto& frameTime = ctx.frameTime;
    auto& frameRate = ctx.frameRate;
    auto& frameTimesCalculated = ctx.frameTimesCalculated;
    auto& menuResScale = ctx.menuResScale;
    auto& io = ctx.io;

    if (!_isVisible)
        return;

    // Check for GPU support once and reuse the result in all menu sections.
    // DXVK might call Vulkan device creation, which would destroy our objects.
    State::Instance().vulkanSkipHooks = true;
    ctx.primaryGpu =
        std::make_unique<std::decay_t<decltype(IdentifyGpu::getPrimaryGpu())>>(IdentifyGpu::getPrimaryGpu());
    State::Instance().vulkanSkipHooks = false;

    // Overlay font
    if (config->UseHQFont.value_or_default())
        ImGui::PushFontSize(std::round(menuResScale * fontSize));

    // If overlay is not visible frame needs to be inited
    if (!frameTimesCalculated)
    {
        float frameCnt = 0;
        frameTime = 0;
        for (size_t i = 299; i > 199; i--)
        {
            if (state.frameTimes[i] > 0.0)
            {
                frameTime += state.frameTimes[i];
                frameCnt++;
            }
        }

        frameTime /= frameCnt;
        frameRate = 1000.0 / frameTime;
    }

    ImGuiWindowFlags flags = 0;
    flags |= ImGuiWindowFlags_NoSavedSettings;
    flags |= ImGuiWindowFlags_NoCollapse;
    flags |= ImGuiWindowFlags_AlwaysAutoResize;

    // Fixed width, only the tab content scrolls. Keeps the menu from growing or shrinking when tabs change
    // Height can be changed by the user with the resize grip and is stored unscaled in the config
    ImGuiWindowFlags mainFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    const bool hqFont = config->UseHQFont.value_or_default();
    const float mockPx = hqFont ? ImGui::GetFontSize() / kMenuFontPx : std::max(menuResScale, 0.5f);
    const float menuFontPx = ImGui::GetFontSize() * (hqFont ? 1.0f : menuResScale);
    const float menuMargin = 16.0f * menuResScale;

    const float menuWidth =
        std::max(std::min(WholePx(kMenuWidthPx * mockPx), ImFloor(io.DisplaySize.x - menuMargin * 2.0f)), 200.0f);
    const float menuMaxHeight =
        std::max(std::min(WholePx(kMenuMaxHeightPx * mockPx), ImFloor(io.DisplaySize.y - menuMargin * 2.0f)), 200.0f);
    const float defaultHeight =
        std::clamp(config->MenuHeight.value_or(750.0f) * menuResScale, 450.0f, menuMaxHeight);

    ImGui::SetNextWindowSize(ImVec2(menuWidth, defaultHeight), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(menuWidth, 400.0f), ImVec2(menuWidth, menuMaxHeight));

    // Main menu window, fixed ID as the game name can show up later
    windowTitle = StrFmt("GNU-Upscaler - %s%s###GnuUpscalerMenu", state.gameExe.c_str(),
                         state.gameName.empty() ? "" : StrFmt(" - %s", state.gameName.c_str()).c_str());

    MainMenuTheme theme;
    theme.Push(mockPx, menuFontPx);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(WholePx(12.0f * mockPx),
                               ImMax((WholePx(25.0f * mockPx) - ImGui::GetFontSize()) * 0.5f, 0.0f)));
    ImGui::PushStyleColor(ImGuiCol_Text, ThemeColor(MenuColor::White));
    const bool mainOpen = ImGui::Begin(windowTitle.c_str(), NULL, mainFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    if (mainOpen)
    {
        if (!config->UseHQFont.value_or_default())
            ImGui::SetWindowFontScale(menuResScale);

        // Update and config notices shown above the tabs.
        RenderMainMenuHeaderMessages(ctx);

        // Game name, API, GPU and input, above the tabs.
        RenderGameInfoRow(state, *ctx.primaryGpu);

        // Scrollable content area with pinned footer
        const float footerHeight = FooterHeight();
        ImGui::BeginChild("##GnuTabBody", ImVec2(0.0f, -footerHeight), false, ImGuiWindowFlags_None);
        RenderMainMenuTable(ctx);
        ImGui::EndChild();

        // Graphs and buttons, always visible regardless of the selected tab.
        RenderMainMenuFooter(ctx);

        auto winSize = ImGui::GetWindowSize();
        auto winPos = ImGui::GetWindowPos();

        // Menu was resized by the user
        const float menuHeight = config->MenuHeight.value_or(815.0f) * menuResScale;
        if (std::abs(winSize.y - menuHeight) > 0.5f)
            config->MenuHeight = std::round(winSize.y / menuResScale);

        if (lastPosition.x < -900.0f || (lastPosition.x >= winPos.x - 1.0f && lastPosition.y >= winPos.y - 1.0f &&
                                         lastPosition.x <= winPos.x + 1.0f && lastPosition.y <= winPos.y + 1.0f))
        {
            float posX;
            float posY;

            posX = ((float) io.DisplaySize.x - winSize.x) / 2.0f;
            posY = ((float) io.DisplaySize.y - winSize.y) / 2.0f;

            // don't position menu outside of screen
            if (posX < 0.0 || posY < 0.0)
            {
                posX = 50;
                posY = 50;
            }

            ImGui::SetWindowPos(ImVec2 { posX, posY });
            lastPosition.x = posX;
            lastPosition.y = posY;
        }

        // Blurred game image behind the window, the semi transparent window background tints it
        if (_bgBlurTexture != ImTextureID_Invalid && config->MenuBlur.value_or_default() &&
            ImGui::GetStyleColorVec4(ImGuiCol_WindowBg).w < 1.0f)
        {
            const ImVec2 blurMin = ImGui::GetWindowPos();
            const ImVec2 blurMax = ImVec2(blurMin.x + ImGui::GetWindowWidth(), blurMin.y + ImGui::GetWindowHeight());
            const ImVec2 uvMul = ImVec2(_bgBlurUVScale.x / io.DisplaySize.x, _bgBlurUVScale.y / io.DisplaySize.y);

            ImGui::GetBackgroundDrawList()->AddImageRounded(
                _bgBlurTexture, blurMin, blurMax, ImVec2(blurMin.x * uvMul.x, blurMin.y * uvMul.y),
                ImVec2(blurMax.x * uvMul.x, blurMax.y * uvMul.y), IM_COL32_WHITE, ImGui::GetStyle().WindowRounding);

            _bgBlurUsed = true;
        }

        ImGui::End();
    }

    // Detached utility windows owned by the main menu.
    RenderMipmapBiasWindow(ctx, flags);
    RenderHudlessResourcesWindow(ctx, flags);

    theme.Pop();

    if (config->UseHQFont.value_or_default())
        ImGui::PopFontSize();
}

void KeyUp(UINT vKey)
{
    inputMenu = vKey == Config::Instance()->ShortcutKey.value_or_default();
    inputFps = vKey == Config::Instance()->FpsShortcutKey.value_or_default();
    inputFG = vKey == Config::Instance()->FGShortcutKey.value_or_default();
    inputFpsCycle = vKey == Config::Instance()->FpsCycleShortcutKey.value_or_default();
}

bool MenuCommon::NeedsMenuFrame(const RenderMenuContext& ctx)
{
    return (!ctx.config->DisableSplash.value_or_default() && ctx.now > splashStart && ctx.now < splashLimit) ||
           ctx.config->ShowFps.value_or_default() || _isVisible || !ImGui::notifications.empty();
}

bool MenuCommon::PrepareMenuFrameInternal(RenderMenuContext& ctx)
{
    // Applied here, the feature isn't safe to read from the plugin's thread, kept until there is one
    if (ctx.currentFeature != nullptr && PluginApi::TakeReInitRequest())
        ReInitUpscaler();

    // 1) Collect timing and input state before any ImGui drawing.
    UpdateRenderTiming(ctx);
    UpdateMenuInputMode(ctx);
    HandleMenuShortcuts(ctx);

    // 2) Prepare one-shot notifications and check whether any overlay or UI needs an ImGui frame.
    UpdateVersionAndStartupNotifications(ctx);
    return NeedsMenuFrame(ctx);
}

std::unique_ptr<MenuCommon::RenderMenuContext> MenuCommon::_menuCtxPool;

bool MenuCommon::PrepareFrame()
{
    if (_preparedMenuCtx)
    {
        _menuCtxPool = std::move(_preparedMenuCtx);
        _preparedMenuCtx.reset();
    }

    if (!_isInited)
        return false;

    ImGuiIO& io = ImGui::GetIO();
    std::unique_ptr<RenderMenuContext> ctx;
    if (_menuCtxPool && &_menuCtxPool->io == &io)
    {
        ctx = std::move(_menuCtxPool);
        ctx->now = 0.0;
        ctx->currentFeature = nullptr;
        ctx->newFrame = false;
        ctx->menuResScale = 1.0f;
        ctx->frameTime = 0.0;
        ctx->frameRate = 0.0;
        ctx->fgOutputFrameTimeMs = 0.0;
        ctx->frameTimesCalculated = false;
    }
    else
    {
        ctx = std::unique_ptr<RenderMenuContext>(new RenderMenuContext { State::Instance(), Config::Instance(), io });
    }
    ctx->now = Util::MillisecondsNow();
    ctx->currentFeature = ctx->state.currentFeature;

    if (!PrepareMenuFrameInternal(*ctx))
    {
        OptiInput::EndFrame(_isVisible);
        _menuCtxPool = std::move(ctx);
        return false;
    }

    _preparedMenuCtx = std::move(ctx);
    return true;
}

bool MenuCommon::RenderMenu()
{
    if (!_isInited)
    {
        if (_preparedMenuCtx)
            _menuCtxPool = std::move(_preparedMenuCtx);
        _preparedMenuCtx.reset();
        return false;
    }

    if (!_preparedMenuCtx && !PrepareFrame())
        return false;

    auto preparedCtx = std::move(_preparedMenuCtx);
    RenderMenuContext& ctx = *preparedCtx;

    // 3) Start the ImGui frame after the backend *_NewFrame() has run.
    BeginMenuFrameIfNeeded(ctx);
    OptiInput::EndFrame(_isVisible);

    // 4) Draw lightweight overlay windows first, preserving the original order.
    ctx.menuResScale = MenuResolutionScale(ctx.io);

    // The overlays share the style with the menu, so it's scaled before them even when the menu is closed
    if (ctx.newFrame && lastMenuScale != ctx.menuResScale)
    {
        lastMenuScale = ctx.menuResScale;

        // if UI scale is changed rescale the style
        ImGuiStyle& style = ImGui::GetStyle();
        ImGuiStyle styleold = style; // Backup colors
        style = ImGuiStyle();        // IMPORTANT: ScaleAllSizes will change the original size,
                                     // so we should reset all style config

        ApplyThemeStyle();

        style.ScaleAllSizes(ctx.menuResScale);
        style.MouseCursorScale = 1.0f;
        CopyMemory(style.Colors, styleold.Colors, sizeof(style.Colors)); // Restore colors
    }

    RenderSplashWindow(ctx);
    RenderNotifications(ctx);
    UpdateFrameTimeAverages(ctx);
    RenderPerformanceOverlay(ctx);

    // 4) Draw the full settings menu last so popups and child windows keep their existing behavior.
    RenderMainMenuWindow(ctx);

    const bool drewNewFrame = ctx.newFrame;
    if (drewNewFrame)
        ImGui::EndFrame();

    _menuCtxPool = std::move(preparedCtx);
    return drewNewFrame;
}

void MenuCommon::Init(HWND InHwnd, bool isUWP)
{
    // Reset shutdown flag in case of re-init
    State::Instance().isShuttingDown = false;

    HWND oldHandle = nullptr;

    if (_handle != nullptr)
    {
        oldHandle = _handle;
        LOG_DEBUG("Old Handle: {:X}, ImGui Handle: {:X}", (size_t) oldHandle,
                  (size_t) ImGui::GetMainViewport()->PlatformHandleRaw);
    }

    _handle = InHwnd;
    _isVisible = false;
    _isUWP = isUWP;
    lastPosition = { -1000.0f, -1000.0f };

    LOG_DEBUG("Handle: {0:X}", (size_t) _handle);

    // In case d3d12 wasn't yet used up to this point, try to update GPU info late here
    IdentifyGpu::updateD3d12Capabilities();

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();

    ImGuiIO& io = ImGui::GetIO();
    (void) io;

    hasGamepad = (io.BackendFlags | ImGuiBackendFlags_HasGamepad) > 0;
    io.BackendFlags &= 30;
    io.ConfigFlags = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoKeyboard;

    io.MouseDrawCursor = _isVisible;
    io.WantCaptureKeyboard = _isVisible;
    io.WantCaptureMouse = _isVisible;
    io.WantSetMousePos = _isVisible;

    io.IniFilename = io.LogFilename = nullptr;

    bool initResult = false;

    if (io.BackendPlatformUserData == nullptr)
    {
        if (!isUWP)
        {
            initResult = ImGui_ImplWin32_Init(InHwnd);
            LOG_DEBUG("ImGui_ImplWin32_Init result: {0}", initResult);
        }
        else
        {
            initResult = ImGui_ImplUwp_Init(InHwnd);
            ImGui_BindUwpKeyUp(KeyUp);
            LOG_DEBUG("ImGui_ImplUwp_Init result: {0}", initResult);
        }
    }

    if (io.Fonts->Fonts.empty() && Config::Instance()->UseHQFont.value_or_default())
    {
        ImFontAtlas* atlas = io.Fonts;
        atlas->Clear();

        // This automatically becomes the next default font
        ImFontConfig fontConfig;

        if (Config::Instance()->FontSize.has_value())
            fontSize = Config::Instance()->FontSize.value();

        if (Config::Instance()->TTFFontPath.has_value())
        {
            io.FontDefault =
                atlas->AddFontFromFileTTF(wstring_to_string(Config::Instance()->TTFFontPath.value()).c_str(), fontSize,
                                          &fontConfig, io.Fonts->GetGlyphRangesDefault());
        }
        else
        {
            io.FontDefault = atlas->AddFontFromMemoryCompressedBase85TTF(hack_compressed_compressed_data_base85,
                                                                         fontSize, &fontConfig);
        }
    }

    if (!Config::Instance()->OverlayMenu.value_or_default())
    {
        _hdrTonemapApplied = false;
    }

    DWORD hwndPid = 0;
    DWORD hwndTid = GetWindowThreadProcessId(_handle, &hwndPid);

    LOG_DEBUG("HWND: {:X}, IsWindow: {}, HWND PID: {}, Current PID: {}, HWND TID: {}, Current TID: {}",
              (ULONG64) _handle, IsWindow(_handle), hwndPid, GetCurrentProcessId(), hwndTid, GetCurrentThreadId());

    OptiInput::Initialize(_handle, isUWP);

    ApplyThemeStyle();
    _isInited = true;
}

void MenuCommon::Shutdown()
{
    _preparedMenuCtx.reset();

    if (!MenuCommon::_isInited)
        return;

    // if (_oWndProc != nullptr)
    //{
    //     auto handle = (HWND) ImGui::GetMainViewport()->PlatformHandleRaw;
    //     SetLastError(0);
    //     auto restoreResult = SetWindowLongPtr(handle, GWLP_WNDPROC, (LONG_PTR) _oWndProc);
    //     auto error = GetLastError();

    //    if (restoreResult == 0 && error != 0)
    //    {
    //        LOG_ERROR("Failed to restore old WndProc. Error: {:X}", error);
    //    }

    //    _oWndProc = nullptr;
    //}

    if (!_isUWP)
        ImGui_ImplWin32_Shutdown();
    else
        ImGui_ImplUwp_Shutdown();

    ImGui::DestroyContext();

    // The font was in the destroyed context's atlas
    gOverlayFont = nullptr;
    gOverlayFontName.clear();
    gOverlayLetterSpacing = 0.0f;

    _handle = nullptr;
    _isInited = false;
    _isVisible = false;
}

void MenuCommon::HideMenu()
{
    if (!_isVisible)
        return;

    _isVisible = false;

    ImGuiIO& io = ImGui::GetIO();
    (void) io;

    _showMipmapCalcWindow = false;
    _showHudlessWindow = false;

    io.MouseDrawCursor = _isVisible;
    io.WantCaptureKeyboard = _isVisible;
    io.WantCaptureMouse = _isVisible;
}
