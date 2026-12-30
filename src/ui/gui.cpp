#include "ui/gui.h"
#include "app/engine.h"
#include "app/presets.h"
#include "audio/wasapi_io.h"
#include "dsp/spectral_denoise.h"
#include "dsp/spectrum.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <ctime>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

using namespace Gdiplus;

namespace mc {
namespace {

// ---------- palette ----------
const Color kBg(255, 12, 15, 20);
const Color kBgTop(255, 16, 20, 27);
const Color kCard(255, 22, 27, 35);
const Color kCardHi(255, 27, 33, 43);
const Color kCardBorder(255, 36, 45, 58);
const Color kField(255, 24, 30, 39);
const Color kText(255, 233, 240, 247);
const Color kMuted(255, 148, 161, 176);
const Color kDim(255, 96, 109, 124);
const Color kAccent(255, 56, 189, 248);
const Color kAccent2(255, 103, 232, 249);
const Color kGreen(255, 52, 211, 153);
const Color kRed(255, 248, 113, 113);
const Color kAmber(255, 251, 191, 36);
const Color kTrack(255, 44, 54, 68);
const Color kInputLine(255, 126, 140, 156);

const UINT kTrayMsg = WM_APP + 1;

enum CtrlId {
    C_None = 0,
    C_Minimize,
    C_Close,
    C_More,
    C_StartStop,
    C_Calibrate,
    C_Record,
    C_Bypass,
    C_Monitor,
    C_MonitorVol,
    C_DropMic,
    C_DropOut,
    C_PresetStudio,
    C_PresetPodcast,
    C_PresetNoise,
    C_PresetRecording,
    C_TogRnnoise,
    C_SldRnnoise,
    C_TogSpectral,
    C_SldSpectral,
    C_TogEq,
    C_SldLow,
    C_SldMud,
    C_SldHarsh,
    C_SldAir,
    C_TogDeess,
    C_SldDeessThr,
    C_SldDeessRatio,
    C_TogWarmth,
    C_SldWarmth,
    C_TogGate,
    C_SldGateThr,
    C_TogComp,
    C_SldCompThr,
    C_SldCompRatio,
    C_SldCompMakeup,
    C_SldInGain,
    C_SldOutGain,
    C_Count
};

enum CtrlType { CT_Button = 1, CT_Toggle, CT_Slider, CT_Dropdown, CT_Preset, CT_HoldButton, CT_WinButton };

struct Ctrl {
    int id = C_None;
    int type = 0;
    RectF rect;
    float trackX = 0, trackW = 0;
};

struct SliderDef {
    int id;
    const wchar_t* label;
    float minV;
    float maxV;
    int kind; // 0 = dB signed, 1 = percent, 2 = ratio
};

const SliderDef kSliderDefs[] = {
    {C_MonitorVol, L"Volume", 0.0f, 100.0f, 1},
    {C_SldRnnoise, L"Kekuatan", 0.0f, 100.0f, 1},
    {C_SldSpectral, L"Kekuatan", 0.0f, 100.0f, 1},
    {C_SldLow, L"Hangat (Low)", -6.0f, 9.0f, 0},
    {C_SldMud, L"Mud", -6.0f, 3.0f, 0},
    {C_SldHarsh, L"Cempreng (Harsh)", -9.0f, 2.0f, 0},
    {C_SldAir, L"Udara (Air)", -6.0f, 4.0f, 0},
    {C_SldDeessThr, L"Threshold", -40.0f, -10.0f, 0},
    {C_SldDeessRatio, L"Ratio", 1.0f, 8.0f, 2},
    {C_SldWarmth, L"Drive", 0.0f, 100.0f, 1},
    {C_SldGateThr, L"Threshold", -60.0f, -20.0f, 0},
    {C_SldCompThr, L"Threshold", -36.0f, 0.0f, 0},
    {C_SldCompRatio, L"Ratio", 1.0f, 8.0f, 2},
    {C_SldCompMakeup, L"Makeup", 0.0f, 12.0f, 0},
    {C_SldInGain, L"Input Gain", -12.0f, 18.0f, 0},
    {C_SldOutGain, L"Output Gain", -12.0f, 12.0f, 0},
};

const SliderDef* sliderDef(int id) {
    for (const auto& d : kSliderDefs) {
        if (d.id == id) return &d;
    }
    return nullptr;
}

std::wstring formatValue(const SliderDef& d, float v) {
    wchar_t buf[64];
    if (d.kind == 0) swprintf(buf, 64, L"%+.1f dB", v);
    else if (d.kind == 1) swprintf(buf, 64, L"%.0f%%", v);
    else swprintf(buf, 64, L"%.1f:1", v);
    return buf;
}

std::wstring fmt(const wchar_t* f, ...) {
    wchar_t buf[512];
    va_list args;
    va_start(args, f);
    vswprintf(buf, 512, f, args);
    va_end(args);
    return buf;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

// ---------- drawing helpers ----------
void addRoundRect(GraphicsPath& path, const RectF& r, float rad) {
    float maxR = std::min(r.Width, r.Height) * 0.5f;
    if (rad > maxR) rad = maxR;
    if (rad < 0.0f) rad = 0.0f;
    float d = rad * 2.0f;
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fillRound(Graphics& g, const RectF& r, float rad, const Color& c) {
    GraphicsPath p;
    addRoundRect(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}

void strokeRound(Graphics& g, const RectF& r, float rad, const Color& c, float width) {
    GraphicsPath p;
    addRoundRect(p, r, rad);
    Pen pen(c, width);
    g.DrawPath(&pen, &p);
}

enum Align { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2 };
enum VAlign { AV_TOP = 0, AV_MIDDLE = 1, AV_BOTTOM = 2 };

void drawText(Graphics& g, const std::wstring& s, Font* font, const Color& c, const RectF& r,
              int align = AL_LEFT, int valign = AV_MIDDLE, bool wrap = false) {
    StringFormat sf;
    sf.SetAlignment(align == AL_LEFT ? StringAlignmentNear : (align == AL_CENTER ? StringAlignmentCenter : StringAlignmentFar));
    sf.SetLineAlignment(valign == AV_TOP ? StringAlignmentNear : (valign == AV_MIDDLE ? StringAlignmentCenter : StringAlignmentFar));
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(wrap ? 0 : StringFormatFlagsNoWrap);
    SolidBrush b(c);
    g.DrawString(s.c_str(), static_cast<INT>(s.size()), font, r, &sf, &b);
}

void drawTextPath(Graphics& g, const std::wstring& s, Font* font, const Color& c, const RectF& r,
                  int align = AL_LEFT, int valign = AV_MIDDLE) {
    StringFormat sf;
    sf.SetAlignment(align == AL_LEFT ? StringAlignmentNear : (align == AL_CENTER ? StringAlignmentCenter : StringAlignmentFar));
    sf.SetLineAlignment(valign == AV_TOP ? StringAlignmentNear : (valign == AV_MIDDLE ? StringAlignmentCenter : StringAlignmentFar));
    sf.SetTrimming(StringTrimmingEllipsisPath);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush b(c);
    g.DrawString(s.c_str(), static_cast<INT>(s.size()), font, r, &sf, &b);
}

// ---------- App ----------
struct App {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    UINT dpi = 96;
    float s = 1.0f;
    int clientW = 0, clientH = 0;

    Engine engine;
    std::vector<AudioDeviceInfo> caps, rends;
    int capSel = 0, outSel = 0;
    DspParams params;
    std::string presetId = "studio";
    NoiseProfile profile;
    bool hasProfile = false;
    bool monitorOn = false;
    float monitorVol = 0.8f;
    bool running = false;
    bool bypassHeld = false;
    bool calibrating = false;
    std::chrono::steady_clock::time_point calStart;
    std::wstring statusMsg;
    Color statusColor = kMuted;
    std::wstring recPath;
    EngineSnapshot snap;

    Font* fTitle = nullptr;
    Font* fCard = nullptr;
    Font* fStage = nullptr;
    Font* fLabel = nullptr;
    Font* fValue = nullptr;
    Font* fBtn = nullptr;
    Font* fBtnSmall = nullptr;
    Font* fPill = nullptr;
    Font* fSmall = nullptr;
    Font* fTiny = nullptr;

    std::array<Ctrl, C_Count> ctrls;
    int hoverId = C_None;
    int dragId = C_None;
    int openDropdown = C_None;
    int ddHover = -1;
    RectF ddPopup;
    std::vector<RectF> ddItemRects;
    bool draggingWindow = false;
    POINT dragCursorStart{0, 0};
    POINT dragWindowStart{0, 0};

    bool autoStart = false;
    bool trayAdded = false;
    bool trayBalloonShown = false;
    HICON trayIcon = nullptr;
    bool moreMenuOpen = false;
    int moreHover = -1;
    RectF rMoreMenu;
    std::vector<RectF> moreItemRects;
    bool trayStateRunning = false;
    bool trayStateRec = false;

    std::wstring settingsDir;
    std::wstring settingsPath;
    std::wstring calPath;
    std::wstring recordingsDir;
    bool recordingsDirCustom = false;
    std::wstring statusDetail;
    std::wstring statusLink;

    RectF rHeader, rSpecCard, rLevelCard, rPresetCard, rSpecPlot;
    RectF rCardNoise, rCardEq, rCardDeess, rCardWarm, rCardGate, rCardComp, rCardGain;
    RectF rStartStop, rCalibrate, rStatusPill, rDropMic, rDropOut, rMonitor, rMonitorVol, rBypass, rRecord;
    RectF rMin, rClose, rMore, rStatusLine, rDragRegion;
    std::array<RectF, 4> rPresetPills;
};

App* g_app = nullptr;

void createFonts(App& a) {
    auto del = [](Font*& f) { if (f) { delete f; f = nullptr; } };
    del(a.fTitle); del(a.fCard); del(a.fStage); del(a.fLabel); del(a.fValue);
    del(a.fBtn); del(a.fBtnSmall); del(a.fPill); del(a.fSmall); del(a.fTiny);
    FontFamily fam(L"Segoe UI");
    float sc = a.s;
    a.fTitle = new Font(&fam, 28.0f * sc, FontStyleBold, UnitPixel);
    a.fCard = new Font(&fam, 11.5f * sc, FontStyleBold, UnitPixel);
    a.fStage = new Font(&fam, 15.5f * sc, FontStyleBold, UnitPixel);
    a.fLabel = new Font(&fam, 14.0f * sc, FontStyleRegular, UnitPixel);
    a.fValue = new Font(&fam, 13.0f * sc, FontStyleRegular, UnitPixel);
    a.fBtn = new Font(&fam, 14.5f * sc, FontStyleBold, UnitPixel);
    a.fBtnSmall = new Font(&fam, 13.0f * sc, FontStyleBold, UnitPixel);
    a.fPill = new Font(&fam, 12.5f * sc, FontStyleBold, UnitPixel);
    a.fSmall = new Font(&fam, 12.5f * sc, FontStyleRegular, UnitPixel);
    a.fTiny = new Font(&fam, 11.0f * sc, FontStyleRegular, UnitPixel);
}

// ---------- more menu model ----------
enum MoreAction { MA_None = 0, MA_AutoStart, MA_PickFolder, MA_OpenRec, MA_ResetFolder, MA_HideTray, MA_Exit };

struct MoreItem {
    int action = MA_None;
    std::wstring label;
    bool toggle = false;
    bool info = false;
    bool danger = false;
};

std::wstring currentRecordingsDir(const App& a) {
    if (!a.recordingsDir.empty()) return a.recordingsDir;
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    return (std::filesystem::path(exePath).parent_path() / L"recordings").wstring();
}

std::vector<MoreItem> moreItems(const App& a) {
    std::vector<MoreItem> v;
    auto add = [&](int action, const std::wstring& label, bool toggle, bool info, bool danger) {
        MoreItem it;
        it.action = action;
        it.label = label;
        it.toggle = toggle;
        it.info = info;
        it.danger = danger;
        v.push_back(it);
    };
    add(MA_None, L"Folder: " + currentRecordingsDir(a), false, true, false);
    add(MA_AutoStart, L"Mulai otomatis dengan Windows", true, false, false);
    add(MA_PickFolder, L"Pilih folder rekaman...", false, false, false);
    add(MA_OpenRec, L"Buka folder rekaman", false, false, false);
    if (a.recordingsDirCustom) add(MA_ResetFolder, L"Pakai folder default", false, false, false);
    add(MA_HideTray, L"Sembunyikan ke tray", false, false, false);
    add(MA_Exit, L"Keluar", false, false, true);
    return v;
}

void layoutMoreMenu(App& a) {
    auto items = moreItems(a);
    float sc = a.s;
    float mw = 340.0f * sc;
    float infoH = 26.0f * sc;
    float rowH = 42.0f * sc;
    float h = 8.0f * sc;
    for (const auto& it : items) h += it.info ? infoH : rowH;
    h += 16.0f * sc;
    a.rMoreMenu = RectF(static_cast<float>(a.clientW) - 20.0f * sc - mw, 60.0f * sc, mw, h);
    a.moreItemRects.clear();
    float ix = a.rMoreMenu.X + 8.0f * sc;
    float iw = mw - 16.0f * sc;
    float iy = a.rMoreMenu.Y + 8.0f * sc;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i + 1 == items.size()) iy += 8.0f * sc;
        float rh = items[i].info ? infoH : rowH;
        a.moreItemRects.push_back(RectF(ix, iy, iw, rh));
        iy += rh;
    }
}

// ---------- layout ----------
void layout(App& a) {
    const float W = static_cast<float>(a.clientW);
    const float H = static_cast<float>(a.clientH);
    const float sc = a.s;
    const float M = 28.0f * sc;
    const float gap = 16.0f * sc;

    // Top bar
    a.rHeader = RectF(0, 0, W, 72.0f * sc);
    a.rClose = RectF(W - 46.0f * sc, 20.0f * sc, 32.0f * sc, 32.0f * sc);
    a.rMin = RectF(W - 84.0f * sc, 20.0f * sc, 32.0f * sc, 32.0f * sc);
    a.rMore = RectF(W - 122.0f * sc, 20.0f * sc, 32.0f * sc, 32.0f * sc);
    float rightEdge = W - 134.0f * sc;
    a.rStartStop = RectF(rightEdge - 128.0f * sc, 16.0f * sc, 128.0f * sc, 40.0f * sc);
    a.rCalibrate = RectF(a.rStartStop.X - 12.0f * sc - 166.0f * sc, 16.0f * sc, 166.0f * sc, 40.0f * sc);
    a.rStatusPill = RectF(a.rCalibrate.X - 12.0f * sc - 108.0f * sc, 21.0f * sc, 108.0f * sc, 30.0f * sc);
    a.rDragRegion = RectF(0, 0, a.rStatusPill.X - 8.0f * sc, 74.0f * sc);

    // Control bar
    float barY = 84.0f * sc;
    float barH = 46.0f * sc;
    a.rDropMic = RectF(M, barY, 332.0f * sc, barH);
    a.rDropOut = RectF(a.rDropMic.X + a.rDropMic.Width + 14.0f * sc, barY, 282.0f * sc, barH);
    float mx = a.rDropOut.X + a.rDropOut.Width + 20.0f * sc;
    a.rMonitor = RectF(mx, barY + 11.0f * sc, 44.0f * sc, 24.0f * sc);
    a.rMonitorVol = RectF(mx + 152.0f * sc, barY, 104.0f * sc, barH);
    float recW = 132.0f * sc;
    a.rRecord = RectF(W - M - recW, barY, recW, barH);
    float bypW = 112.0f * sc;
    a.rBypass = RectF(a.rRecord.X - 12.0f * sc - bypW, barY, bypW, barH);

    // Main area
    float mainY = barY + barH + 22.0f * sc;
    float mainBottom = H - 28.0f * sc;
    float leftW = 384.0f * sc;
    float leftX = M;
    float rightX = leftX + leftW + 18.0f * sc;
    float rightW = W - M - rightX;
    float subW = (rightW - 18.0f * sc) * 0.5f;
    float colAx = rightX;
    float colBx = rightX + subW + 18.0f * sc;

    // Left column
    float y = mainY;
    a.rSpecCard = RectF(leftX, y, leftW, 250.0f * sc); y += a.rSpecCard.Height + gap;
    a.rLevelCard = RectF(leftX, y, leftW, 200.0f * sc); y += a.rLevelCard.Height + gap;
    a.rPresetCard = RectF(leftX, y, leftW, 170.0f * sc); y += a.rPresetCard.Height + 14.0f * sc;
    a.rStatusLine = RectF(leftX + 4.0f * sc, y, leftW - 8.0f * sc, mainBottom - y);
    a.rSpecPlot = RectF(a.rSpecCard.X + 46.0f * sc, a.rSpecCard.Y + 40.0f * sc,
                        a.rSpecCard.Width - 66.0f * sc, a.rSpecCard.Height - 40.0f * sc - 30.0f * sc);

    // Right column A
    y = mainY;
    a.rCardNoise = RectF(colAx, y, subW, 232.0f * sc); y += a.rCardNoise.Height + gap;
    a.rCardEq = RectF(colAx, y, subW, 280.0f * sc); y += a.rCardEq.Height + gap;
    a.rCardDeess = RectF(colAx, y, subW, mainBottom - y);

    // Right column B
    y = mainY;
    float availB = mainBottom - y;
    float hWarm = 132.0f * sc;
    float hGate = 132.0f * sc;
    float hComp = 240.0f * sc;
    float hGain = availB - (hWarm + hGate + hComp + 3.0f * gap);
    if (hGain < 150.0f * sc) hGain = 150.0f * sc;
    a.rCardWarm = RectF(colBx, y, subW, hWarm); y += hWarm + gap;
    a.rCardGate = RectF(colBx, y, subW, hGate); y += hGate + gap;
    a.rCardComp = RectF(colBx, y, subW, hComp); y += hComp + gap;
    a.rCardGain = RectF(colBx, y, subW, hGain);

    // Controls
    for (auto& c : a.ctrls) c = Ctrl{};
    auto add = [&](int id, int type, const RectF& r) {
        a.ctrls[id].id = id;
        a.ctrls[id].type = type;
        a.ctrls[id].rect = r;
    };
    add(C_Minimize, CT_WinButton, a.rMin);
    add(C_Close, CT_WinButton, a.rClose);
    add(C_More, CT_WinButton, a.rMore);

    layoutMoreMenu(a);
    add(C_StartStop, CT_Button, a.rStartStop);
    add(C_Calibrate, CT_Button, a.rCalibrate);
    add(C_Record, CT_Button, a.rRecord);
    add(C_Bypass, CT_HoldButton, a.rBypass);
    add(C_Monitor, CT_Toggle, a.rMonitor);
    add(C_MonitorVol, CT_Slider, a.rMonitorVol);
    a.ctrls[C_MonitorVol].trackX = a.rMonitorVol.X;
    a.ctrls[C_MonitorVol].trackW = a.rMonitorVol.Width;
    add(C_DropMic, CT_Dropdown, a.rDropMic);
    add(C_DropOut, CT_Dropdown, a.rDropOut);

    // Preset pills
    {
        float px = a.rPresetCard.X + 18.0f * sc;
        float py = a.rPresetCard.Y + 42.0f * sc;
        float pw = (a.rPresetCard.Width - 36.0f * sc - 10.0f * sc) * 0.5f;
        float ph = 44.0f * sc;
        int ids[4] = {C_PresetStudio, C_PresetPodcast, C_PresetNoise, C_PresetRecording};
        for (int i = 0; i < 4; ++i) {
            float cx = px + (i % 2) * (pw + 10.0f * sc);
            float cy = py + (i / 2) * (ph + 10.0f * sc);
            a.rPresetPills[i] = RectF(cx, cy, pw, ph);
            add(ids[i], CT_Preset, a.rPresetPills[i]);
        }
    }

    auto placeSlider = [&](int id, const RectF& card, float rowTop, float padX) {
        Ctrl& c = a.ctrls[id];
        c.id = id;
        c.type = CT_Slider;
        c.trackX = card.X + padX;
        c.trackW = card.Width - 2.0f * padX;
        c.rect = RectF(c.trackX - 10.0f * sc, rowTop - 4.0f * sc, c.trackW + 20.0f * sc, 48.0f * sc);
    };
    auto placeToggle = [&](int id, const RectF& card, float rowTop, float padX) {
        add(id, CT_Toggle, RectF(card.X + card.Width - padX - 44.0f * sc, rowTop, 44.0f * sc, 24.0f * sc));
    };

    {
        const RectF& card = a.rCardNoise;
        float padX = 20.0f * sc;
        placeToggle(C_TogRnnoise, card, card.Y + 42.0f * sc, padX);
        placeSlider(C_SldRnnoise, card, card.Y + 74.0f * sc, padX);
        placeToggle(C_TogSpectral, card, card.Y + 132.0f * sc, padX);
        placeSlider(C_SldSpectral, card, card.Y + 164.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardEq;
        float padX = 20.0f * sc;
        placeToggle(C_TogEq, card, card.Y + 13.0f * sc, padX);
        int ids[4] = {C_SldLow, C_SldMud, C_SldHarsh, C_SldAir};
        for (int i = 0; i < 4; ++i) placeSlider(ids[i], card, card.Y + 50.0f * sc + i * 56.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardDeess;
        float padX = 20.0f * sc;
        placeToggle(C_TogDeess, card, card.Y + 13.0f * sc, padX);
        placeSlider(C_SldDeessThr, card, card.Y + 50.0f * sc, padX);
        placeSlider(C_SldDeessRatio, card, card.Y + 108.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardWarm;
        float padX = 20.0f * sc;
        placeToggle(C_TogWarmth, card, card.Y + 13.0f * sc, padX);
        placeSlider(C_SldWarmth, card, card.Y + 52.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardGate;
        float padX = 20.0f * sc;
        placeToggle(C_TogGate, card, card.Y + 13.0f * sc, padX);
        placeSlider(C_SldGateThr, card, card.Y + 52.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardComp;
        float padX = 20.0f * sc;
        placeToggle(C_TogComp, card, card.Y + 13.0f * sc, padX);
        placeSlider(C_SldCompThr, card, card.Y + 50.0f * sc, padX);
        placeSlider(C_SldCompRatio, card, card.Y + 106.0f * sc, padX);
        placeSlider(C_SldCompMakeup, card, card.Y + 162.0f * sc, padX);
    }
    {
        const RectF& card = a.rCardGain;
        float padX = 20.0f * sc;
        placeSlider(C_SldInGain, card, card.Y + 48.0f * sc, padX);
        placeSlider(C_SldOutGain, card, card.Y + 104.0f * sc, padX);
    }
}

// ---------- settings / paths ----------
void ensureSettingsPaths(App& a) {
    wchar_t* appdata = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata) {
        a.settingsDir = std::wstring(appdata) + L"\\MicClean";
        CoTaskMemFree(appdata);
    } else {
        a.settingsDir = L".";
    }
    std::error_code ec;
    std::filesystem::create_directories(a.settingsDir, ec);
    a.settingsPath = a.settingsDir + L"\\settings.ini";
    a.calPath = a.settingsDir + L"\\calibration.dat";
}

std::wstring getIni(const std::wstring& path, const wchar_t* section, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[1024];
    GetPrivateProfileStringW(section, key, def, buf, 1024, path.c_str());
    return buf;
}
void setIni(const std::wstring& path, const wchar_t* section, const wchar_t* key, const std::wstring& val) {
    WritePrivateProfileStringW(section, key, val.c_str(), path.c_str());
}
float getIniFloat(const std::wstring& path, const wchar_t* section, const wchar_t* key, float def) {
    std::wstring s = getIni(path, section, key, L"");
    if (s.empty()) return def;
    return static_cast<float>(_wtof(s.c_str()));
}
int getIniInt(const std::wstring& path, const wchar_t* section, const wchar_t* key, int def) {
    std::wstring s = getIni(path, section, key, L"");
    if (s.empty()) return def;
    return _wtoi(s.c_str());
}

void loadSettings(App& a) {
    ensureSettingsPaths(a);
    if (!std::filesystem::exists(a.settingsPath)) return;
    std::wstring capId = getIni(a.settingsPath, L"general", L"capture_id", L"");
    std::wstring outId = getIni(a.settingsPath, L"general", L"render_id", L"");
    a.presetId = wideToUtf8(getIni(a.settingsPath, L"general", L"preset", L"studio"));
    if (a.presetId == "custom") a.presetId = "studio";
    a.params = presetParams(a.presetId);
    a.monitorOn = getIniInt(a.settingsPath, L"general", L"monitor", 0) != 0;
    a.monitorVol = getIniFloat(a.settingsPath, L"general", L"monitor_volume", 80.0f) / 100.0f;
    std::wstring recDir = getIni(a.settingsPath, L"general", L"recordings_dir", L"");
    if (!recDir.empty()) {
        a.recordingsDir = recDir;
        a.recordingsDirCustom = true;
    }

    a.params.hpEnable = getIniInt(a.settingsPath, L"params", L"hp_enable", a.params.hpEnable ? 1 : 0) != 0;
    a.params.rnnoiseEnable = getIniInt(a.settingsPath, L"params", L"rnnoise_enable", a.params.rnnoiseEnable ? 1 : 0) != 0;
    a.params.rnnoiseStrength = getIniFloat(a.settingsPath, L"params", L"rnnoise_strength", a.params.rnnoiseStrength * 100.0f) / 100.0f;
    a.params.spectralEnable = getIniInt(a.settingsPath, L"params", L"spectral_enable", a.params.spectralEnable ? 1 : 0) != 0;
    a.params.spectralStrength = getIniFloat(a.settingsPath, L"params", L"spectral_strength", a.params.spectralStrength * 100.0f) / 100.0f;
    a.params.eqEnable = getIniInt(a.settingsPath, L"params", L"eq_enable", a.params.eqEnable ? 1 : 0) != 0;
    a.params.eqLowDb = getIniFloat(a.settingsPath, L"params", L"eq_low", a.params.eqLowDb);
    a.params.eqMudDb = getIniFloat(a.settingsPath, L"params", L"eq_mud", a.params.eqMudDb);
    a.params.eqHarshDb = getIniFloat(a.settingsPath, L"params", L"eq_harsh", a.params.eqHarshDb);
    a.params.eqAirDb = getIniFloat(a.settingsPath, L"params", L"eq_air", a.params.eqAirDb);
    a.params.deesserEnable = getIniInt(a.settingsPath, L"params", L"deesser_enable", a.params.deesserEnable ? 1 : 0) != 0;
    a.params.deesserThresholdDb = getIniFloat(a.settingsPath, L"params", L"deesser_threshold", a.params.deesserThresholdDb);
    a.params.deesserRatio = getIniFloat(a.settingsPath, L"params", L"deesser_ratio", a.params.deesserRatio);
    a.params.warmthEnable = getIniInt(a.settingsPath, L"params", L"warmth_enable", a.params.warmthEnable ? 1 : 0) != 0;
    a.params.warmthDrive = getIniFloat(a.settingsPath, L"params", L"warmth_drive", a.params.warmthDrive * 100.0f) / 100.0f;
    a.params.gateEnable = getIniInt(a.settingsPath, L"params", L"gate_enable", a.params.gateEnable ? 1 : 0) != 0;
    a.params.gateThresholdDb = getIniFloat(a.settingsPath, L"params", L"gate_threshold", a.params.gateThresholdDb);
    a.params.gateFloorDb = getIniFloat(a.settingsPath, L"params", L"gate_floor", a.params.gateFloorDb);
    a.params.compEnable = getIniInt(a.settingsPath, L"params", L"comp_enable", a.params.compEnable ? 1 : 0) != 0;
    a.params.compThresholdDb = getIniFloat(a.settingsPath, L"params", L"comp_threshold", a.params.compThresholdDb);
    a.params.compRatio = getIniFloat(a.settingsPath, L"params", L"comp_ratio", a.params.compRatio);
    a.params.compMakeupDb = getIniFloat(a.settingsPath, L"params", L"comp_makeup", a.params.compMakeupDb);
    a.params.inputGainDb = getIniFloat(a.settingsPath, L"params", L"input_gain", a.params.inputGainDb);
    a.params.outputGainDb = getIniFloat(a.settingsPath, L"params", L"output_gain", a.params.outputGainDb);

    for (size_t i = 0; i < a.caps.size(); ++i) if (a.caps[i].id == capId) a.capSel = static_cast<int>(i);
    for (size_t i = 0; i < a.rends.size(); ++i) if (a.rends[i].id == outId) a.outSel = static_cast<int>(i);

    if (a.profile.load(wideToUtf8(a.calPath))) a.hasProfile = true;
}

void saveSettings(App& a) {
    if (a.settingsPath.empty()) return;
    setIni(a.settingsPath, L"general", L"preset", utf8ToWide(a.presetId));
    setIni(a.settingsPath, L"general", L"monitor", a.monitorOn ? L"1" : L"0");
    setIni(a.settingsPath, L"general", L"monitor_volume", std::to_wstring(a.monitorVol * 100.0f));
    if (!a.caps.empty() && a.capSel >= 0 && a.capSel < static_cast<int>(a.caps.size()))
        setIni(a.settingsPath, L"general", L"capture_id", a.caps[a.capSel].id);
    if (!a.rends.empty() && a.outSel >= 0 && a.outSel < static_cast<int>(a.rends.size()))
        setIni(a.settingsPath, L"general", L"render_id", a.rends[a.outSel].id);
    setIni(a.settingsPath, L"general", L"recordings_dir", a.recordingsDirCustom ? a.recordingsDir : L"");
    auto b = [](bool v) { return v ? L"1" : L"0"; };
    setIni(a.settingsPath, L"params", L"hp_enable", b(a.params.hpEnable));
    setIni(a.settingsPath, L"params", L"rnnoise_enable", b(a.params.rnnoiseEnable));
    setIni(a.settingsPath, L"params", L"rnnoise_strength", std::to_wstring(a.params.rnnoiseStrength * 100.0f));
    setIni(a.settingsPath, L"params", L"spectral_enable", b(a.params.spectralEnable));
    setIni(a.settingsPath, L"params", L"spectral_strength", std::to_wstring(a.params.spectralStrength * 100.0f));
    setIni(a.settingsPath, L"params", L"eq_enable", b(a.params.eqEnable));
    setIni(a.settingsPath, L"params", L"eq_low", std::to_wstring(a.params.eqLowDb));
    setIni(a.settingsPath, L"params", L"eq_mud", std::to_wstring(a.params.eqMudDb));
    setIni(a.settingsPath, L"params", L"eq_harsh", std::to_wstring(a.params.eqHarshDb));
    setIni(a.settingsPath, L"params", L"eq_air", std::to_wstring(a.params.eqAirDb));
    setIni(a.settingsPath, L"params", L"deesser_enable", b(a.params.deesserEnable));
    setIni(a.settingsPath, L"params", L"deesser_threshold", std::to_wstring(a.params.deesserThresholdDb));
    setIni(a.settingsPath, L"params", L"deesser_ratio", std::to_wstring(a.params.deesserRatio));
    setIni(a.settingsPath, L"params", L"warmth_enable", b(a.params.warmthEnable));
    setIni(a.settingsPath, L"params", L"warmth_drive", std::to_wstring(a.params.warmthDrive * 100.0f));
    setIni(a.settingsPath, L"params", L"gate_enable", b(a.params.gateEnable));
    setIni(a.settingsPath, L"params", L"gate_threshold", std::to_wstring(a.params.gateThresholdDb));
    setIni(a.settingsPath, L"params", L"gate_floor", std::to_wstring(a.params.gateFloorDb));
    setIni(a.settingsPath, L"params", L"comp_enable", b(a.params.compEnable));
    setIni(a.settingsPath, L"params", L"comp_threshold", std::to_wstring(a.params.compThresholdDb));
    setIni(a.settingsPath, L"params", L"comp_ratio", std::to_wstring(a.params.compRatio));
    setIni(a.settingsPath, L"params", L"comp_makeup", std::to_wstring(a.params.compMakeupDb));
    setIni(a.settingsPath, L"params", L"input_gain", std::to_wstring(a.params.inputGainDb));
    setIni(a.settingsPath, L"params", L"output_gain", std::to_wstring(a.params.outputGainDb));
}

// ---------- app actions ----------
void setStatus(App& a, const std::wstring& msg, Color c) {
    a.statusMsg = msg;
    a.statusColor = c;
    a.statusDetail.clear();
    a.statusLink.clear();
    if (a.hwnd) InvalidateRect(a.hwnd, nullptr, FALSE);
}

void setStatusEx(App& a, const std::wstring& msg, Color c, const std::wstring& detail, const std::wstring& link) {
    a.statusMsg = msg;
    a.statusColor = c;
    a.statusDetail = detail;
    a.statusLink = link;
    if (a.hwnd) InvalidateRect(a.hwnd, nullptr, FALSE);
}

const wchar_t* kRunKeyPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunValueName = L"MicClean";

bool queryAutoStart() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LONG r = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != 0;
}

bool applyAutoStart(bool enable) {
    HKEY hKey;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    LONG r = ERROR_SUCCESS;
    if (enable) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --autostart";
        r = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(hKey, kRunValueName);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

void setAutoStart(App& a, bool on) {
    if (!applyAutoStart(on)) {
        setStatus(a, L"Gagal mengubah pengaturan auto start", kRed);
        return;
    }
    a.autoStart = on;
    setStatus(a, on ? L"Auto start aktif - MicClean terbuka di tray saat Windows menyala"
                    : L"Auto start dimatikan", on ? kGreen : kMuted);
}

void updateTrayTip(App& a) {
    if (!a.trayAdded || !a.hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = a.hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;
    std::wstring tip = L"MicClean Studio";
    if (a.running) tip += a.snap.recording ? L" - REC" : L" - LIVE";
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void pushParams(App& a) {
    DspParams p = a.params;
    p.bypass = a.bypassHeld;
    a.engine.setParams(p);
}

void markCustom(App& a) {
    if (a.presetId != "custom") a.presetId = "custom";
}

void applyPreset(App& a, const std::string& id) {
    const Preset* p = findPreset(id);
    if (!p) return;
    a.params = p->params;
    a.presetId = p->id;
    pushParams(a);
    setStatus(a, L"Preset: " + utf8ToWide(p->name), kAccent);
}

std::wstring defaultRecordingsDir() {
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::filesystem::path dir = std::filesystem::path(exePath).parent_path() / L"recordings";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (std::filesystem::exists(dir, ec)) return dir.wstring();
    wchar_t* profileDir = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &profileDir)) && profileDir) {
        dir = std::filesystem::path(profileDir) / L"MicClean";
        CoTaskMemFree(profileDir);
        std::filesystem::create_directories(dir, ec);
        return dir.wstring();
    }
    return L".";
}

std::wstring ensureRecordingsDir(App& a) {
    if (a.recordingsDir.empty()) a.recordingsDir = defaultRecordingsDir();
    std::error_code ec;
    std::filesystem::create_directories(a.recordingsDir, ec);
    return a.recordingsDir;
}

void startEngine(App& a) {
    if (a.running) return;
    EngineConfig cfg;
    if (!a.caps.empty() && a.capSel >= 0 && a.capSel < static_cast<int>(a.caps.size())) cfg.captureDeviceId = a.caps[a.capSel].id;
    if (!a.rends.empty() && a.outSel >= 0 && a.outSel < static_cast<int>(a.rends.size())) cfg.renderDeviceId = a.rends[a.outSel].id;
    cfg.monitorEnabled = a.monitorOn;
    cfg.monitorVolume = a.monitorVol;
    cfg.params = a.params;
    cfg.params.bypass = false;
    if (a.hasProfile) a.engine.setNoiseProfile(a.profile);
    std::wstring err;
    if (!a.engine.start(cfg, err)) {
        a.running = false;
        setStatus(a, L"Gagal memulai mic: " + err, kRed);
        return;
    }
    a.running = true;
    a.engine.setMonitorEnabled(a.monitorOn);
    a.engine.setMonitorVolume(a.monitorVol);
    setStatus(a, L"Mic aktif - suara diproses studio chain", kGreen);
    updateTrayTip(a);
}

void stopEngine(App& a) {
    if (!a.running) return;
    a.engine.stop();
    a.running = false;
    a.bypassHeld = false;
    a.calibrating = false;
    a.recPath.clear();
    setStatus(a, L"Mic berhenti", kMuted);
    updateTrayTip(a);
}

void toggleEngine(App& a) {
    if (a.running) stopEngine(a);
    else startEngine(a);
}

void startCalibrationUi(App& a) {
    if (a.calibrating) return;
    if (!a.running) startEngine(a);
    if (!a.running) return;
    a.engine.startCalibration(2.5f);
    a.calibrating = true;
    a.calStart = std::chrono::steady_clock::now();
    setStatus(a, L"Kalibrasi ruangan - jangan bicara 2.5 detik...", kAmber);
}

void toggleRecord(App& a) {
    if (!a.running) {
        setStatus(a, L"Tekan Start dulu sebelum merekam", kAmber);
        return;
    }
    EngineSnapshot snap = a.engine.snapshot();
    if (snap.recording) {
        std::wstring path = a.engine.recordingPath();
        a.engine.stopRecording();
        a.recPath.clear();
        a.snap.recording = false;
        setStatusEx(a, L"Rekaman tersimpan - WAV 24-bit, 48 kHz mono", kGreen, path, path);
        updateTrayTip(a);
        return;
    }
    std::wstring dir = ensureRecordingsDir(a);
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wstring fileName = fmt(L"micclean-%04d%02d%02d-%02d%02d%02d.wav", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring path = dir + L"\\" + fileName;
    std::wstring err;
    if (!a.engine.startRecording(path, L"", err)) {
        setStatus(a, L"Gagal merekam: " + err, kRed);
        return;
    }
    a.recPath = path;
    a.snap.recording = true;
    setStatusEx(a, L"Merekam: " + fileName, kRed, L"WAV 24-bit, 48 kHz mono - " + dir, dir);
    updateTrayTip(a);
}

// ---------- system tray & more menu ----------
enum TrayCmd { TC_Open = 1, TC_StartStop, TC_Monitor, TC_AutoStart, TC_OpenRec, TC_PickFolder, TC_ResetFolder, TC_Exit };

HICON createAppIcon() {
    Bitmap bmp(64, 64, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.Clear(Color(0, 0, 0, 0));
    SolidBrush bg(Color(255, 20, 27, 37));
    g.FillEllipse(&bg, 1.0f, 1.0f, 62.0f, 62.0f);
    Pen ring(kAccent, 3.0f);
    g.DrawEllipse(&ring, 3.5f, 3.5f, 57.0f, 57.0f);
    Pen bar(kAccent, 4.5f);
    bar.SetStartCap(LineCapRound);
    bar.SetEndCap(LineCapRound);
    const float hs[5] = {12.0f, 24.0f, 36.0f, 24.0f, 12.0f};
    for (int i = 0; i < 5; ++i) {
        float x = 14.0f + i * 9.0f;
        g.DrawLine(&bar, x, 32.0f - hs[i] * 0.5f, x, 32.0f + hs[i] * 0.5f);
    }
    HICON icon = nullptr;
    bmp.GetHICON(&icon);
    return icon;
}

void addTrayIcon(App& a) {
    if (a.trayAdded || !a.hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = a.hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = a.trayIcon ? a.trayIcon : LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
    wcsncpy_s(nid.szTip, L"MicClean Studio", _TRUNCATE);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) a.trayAdded = true;
}

void removeTrayIcon(App& a) {
    if (!a.trayAdded || !a.hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = a.hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    a.trayAdded = false;
}

void showMainWindow(App& a) {
    if (!a.hwnd) return;
    a.moreMenuOpen = false;
    a.moreHover = -1;
    ShowWindow(a.hwnd, SW_SHOW);
    if (IsIconic(a.hwnd)) ShowWindow(a.hwnd, SW_RESTORE);
    SetForegroundWindow(a.hwnd);
    InvalidateRect(a.hwnd, nullptr, FALSE);
}

void hideToTray(App& a) {
    if (!a.hwnd) return;
    a.moreMenuOpen = false;
    a.moreHover = -1;
    ShowWindow(a.hwnd, SW_HIDE);
    if (a.trayAdded && !a.trayBalloonShown) {
        a.trayBalloonShown = true;
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = a.hwnd;
        nid.uID = 1;
        nid.uFlags = NIF_INFO;
        nid.dwInfoFlags = NIIF_INFO;
        wcsncpy_s(nid.szInfoTitle, L"MicClean Studio", _TRUNCATE);
        wcsncpy_s(nid.szInfo, L"Masih berjalan di tray. Klik ikon tray untuk membuka kembali.", _TRUNCATE);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

void openRecordingsFolder(App& a) {
    std::wstring dir = ensureRecordingsDir(a);
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void openStatusLink(App& a) {
    if (a.statusLink.empty()) return;
    std::error_code ec;
    if (std::filesystem::is_regular_file(a.statusLink, ec)) {
        std::wstring params = L"/select,\"" + a.statusLink + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(nullptr, L"open", a.statusLink.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

bool pickFolderDialog(App& a, std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg));
    if (FAILED(hr) || !dlg) return false;
    bool ok = false;
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Pilih folder untuk menyimpan rekaman");
    std::wstring startDir = ensureRecordingsDir(a);
    if (!startDir.empty()) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(startDir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
            dlg->SetFolder(folder);
            folder->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(a.hwnd))) {
        IShellItem* res = nullptr;
        if (SUCCEEDED(dlg->GetResult(&res)) && res) {
            PWSTR path = nullptr;
            if (SUCCEEDED(res->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                out = path;
                ok = true;
                CoTaskMemFree(path);
            }
            res->Release();
        }
    }
    dlg->Release();
    return ok;
}

void pickRecordingsFolder(App& a) {
    std::wstring dir;
    if (!pickFolderDialog(a, dir)) return;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    a.recordingsDir = dir;
    a.recordingsDirCustom = true;
    saveSettings(a);
    setStatusEx(a, L"Folder rekaman dipindah", kGreen, dir, dir);
}

void resetRecordingsFolder(App& a) {
    a.recordingsDir.clear();
    a.recordingsDirCustom = false;
    saveSettings(a);
    std::wstring dir = ensureRecordingsDir(a);
    setStatusEx(a, L"Folder rekaman kembali ke default", kGreen, dir, dir);
}

void runMoreAction(App& a, int action) {
    switch (action) {
        case MA_AutoStart: setAutoStart(a, !a.autoStart); break;
        case MA_PickFolder: pickRecordingsFolder(a); break;
        case MA_OpenRec: openRecordingsFolder(a); break;
        case MA_ResetFolder: resetRecordingsFolder(a); break;
        case MA_HideTray: hideToTray(a); break;
        case MA_Exit: PostMessageW(a.hwnd, WM_CLOSE, 0, 0); break;
        default: break;
    }
}

void showTrayMenu(App& a) {
    if (!a.hwnd) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, TC_Open, L"Buka MicClean");
    SetMenuDefaultItem(menu, TC_Open, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, TC_StartStop, a.running ? L"Stop" : L"Mulai");
    AppendMenuW(menu, MF_STRING | (a.monitorOn ? MF_CHECKED : MF_UNCHECKED), TC_Monitor, L"Monitor");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (a.autoStart ? MF_CHECKED : MF_UNCHECKED), TC_AutoStart, L"Mulai otomatis saat Windows menyala");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, TC_PickFolder, L"Pilih folder rekaman...");
    AppendMenuW(menu, MF_STRING, TC_OpenRec, L"Buka folder rekaman");
    if (a.recordingsDirCustom) AppendMenuW(menu, MF_STRING, TC_ResetFolder, L"Pakai folder default");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, TC_Exit, L"Keluar");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(a.hwnd);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, a.hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(a.hwnd, WM_NULL, 0, 0);
    switch (cmd) {
        case TC_Open: showMainWindow(a); break;
        case TC_StartStop:
            toggleEngine(a);
            InvalidateRect(a.hwnd, nullptr, FALSE);
            break;
        case TC_Monitor:
            a.monitorOn = !a.monitorOn;
            a.engine.setMonitorEnabled(a.monitorOn);
            InvalidateRect(a.hwnd, nullptr, FALSE);
            break;
        case TC_AutoStart: setAutoStart(a, !a.autoStart); break;
        case TC_PickFolder: pickRecordingsFolder(a); break;
        case TC_OpenRec: openRecordingsFolder(a); break;
        case TC_ResetFolder: resetRecordingsFolder(a); break;
        case TC_Exit: PostMessageW(a.hwnd, WM_CLOSE, 0, 0); break;
        default: break;
    }
}

// ---------- slider mapping ----------
float sliderValue(const App& a, int id) {
    switch (id) {
        case C_MonitorVol: return a.monitorVol * 100.0f;
        case C_SldRnnoise: return a.params.rnnoiseStrength * 100.0f;
        case C_SldSpectral: return a.params.spectralStrength * 100.0f;
        case C_SldLow: return a.params.eqLowDb;
        case C_SldMud: return a.params.eqMudDb;
        case C_SldHarsh: return a.params.eqHarshDb;
        case C_SldAir: return a.params.eqAirDb;
        case C_SldDeessThr: return a.params.deesserThresholdDb;
        case C_SldDeessRatio: return a.params.deesserRatio;
        case C_SldWarmth: return a.params.warmthDrive * 100.0f;
        case C_SldGateThr: return a.params.gateThresholdDb;
        case C_SldCompThr: return a.params.compThresholdDb;
        case C_SldCompRatio: return a.params.compRatio;
        case C_SldCompMakeup: return a.params.compMakeupDb;
        case C_SldInGain: return a.params.inputGainDb;
        case C_SldOutGain: return a.params.outputGainDb;
        default: return 0.0f;
    }
}

void setSliderValue(App& a, int id, float v) {
    const SliderDef* d = sliderDef(id);
    if (!d) return;
    if (v < d->minV) v = d->minV;
    if (v > d->maxV) v = d->maxV;
    switch (id) {
        case C_MonitorVol:
            a.monitorVol = v / 100.0f;
            a.engine.setMonitorVolume(a.monitorVol);
            return;
        case C_SldRnnoise: a.params.rnnoiseStrength = v / 100.0f; break;
        case C_SldSpectral: a.params.spectralStrength = v / 100.0f; break;
        case C_SldLow: a.params.eqLowDb = v; break;
        case C_SldMud: a.params.eqMudDb = v; break;
        case C_SldHarsh: a.params.eqHarshDb = v; break;
        case C_SldAir: a.params.eqAirDb = v; break;
        case C_SldDeessThr: a.params.deesserThresholdDb = v; break;
        case C_SldDeessRatio: a.params.deesserRatio = v; break;
        case C_SldWarmth: a.params.warmthDrive = v / 100.0f; break;
        case C_SldGateThr: a.params.gateThresholdDb = v; break;
        case C_SldCompThr: a.params.compThresholdDb = v; break;
        case C_SldCompRatio: a.params.compRatio = v; break;
        case C_SldCompMakeup: a.params.compMakeupDb = v; break;
        case C_SldInGain: a.params.inputGainDb = v; break;
        case C_SldOutGain: a.params.outputGainDb = v; break;
        default: return;
    }
    markCustom(a);
    pushParams(a);
}

bool isToggleOn(const App& a, int id) {
    switch (id) {
        case C_Monitor: return a.monitorOn;
        case C_TogRnnoise: return a.params.rnnoiseEnable;
        case C_TogSpectral: return a.params.spectralEnable;
        case C_TogEq: return a.params.eqEnable;
        case C_TogDeess: return a.params.deesserEnable;
        case C_TogWarmth: return a.params.warmthEnable;
        case C_TogGate: return a.params.gateEnable;
        case C_TogComp: return a.params.compEnable;
        default: return false;
    }
}

void toggleControl(App& a, int id) {
    switch (id) {
        case C_Monitor:
            a.monitorOn = !a.monitorOn;
            a.engine.setMonitorEnabled(a.monitorOn);
            return;
        case C_TogRnnoise: a.params.rnnoiseEnable = !a.params.rnnoiseEnable; break;
        case C_TogSpectral:
            a.params.spectralEnable = !a.params.spectralEnable;
            if (a.params.spectralEnable && !a.hasProfile)
                setStatus(a, L"Klik Kalibrasi Ruangan dulu untuk profil noise", kAmber);
            break;
        case C_TogEq: a.params.eqEnable = !a.params.eqEnable; break;
        case C_TogDeess: a.params.deesserEnable = !a.params.deesserEnable; break;
        case C_TogWarmth: a.params.warmthEnable = !a.params.warmthEnable; break;
        case C_TogGate: a.params.gateEnable = !a.params.gateEnable; break;
        case C_TogComp: a.params.compEnable = !a.params.compEnable; break;
        default: return;
    }
    markCustom(a);
    pushParams(a);
}

// ---------- painting ----------
void drawCard(Graphics& g, const RectF& r, const std::wstring& title) {
    float sc = g_app->s;
    fillRound(g, r, 14.0f * sc, kCard);
    strokeRound(g, r, 14.0f * sc, kCardBorder, 1.0f);
    drawText(g, title, g_app->fCard, kMuted, RectF(r.X + 20.0f * sc, r.Y + 13.0f * sc, r.Width - 40.0f * sc, 18.0f * sc), AL_LEFT, AV_MIDDLE);
}

void drawToggle(Graphics& g, const RectF& r, bool on, bool hovered, bool disabled) {
    float sc = g_app->s;
    Color track = on ? kAccent : kTrack;
    if (disabled) track = on ? Color(110, 56, 189, 248) : Color(110, 44, 54, 68);
    if (hovered && !disabled) track = on ? kAccent2 : Color(255, 62, 75, 92);
    fillRound(g, r, r.Height * 0.5f, track);
    float knobD = r.Height - 6.0f * sc;
    float kx = on ? r.X + r.Width - knobD - 3.0f * sc : r.X + 3.0f * sc;
    SolidBrush kb(disabled ? Color(160, 255, 255, 255) : Color(255, 255, 255, 255));
    g.FillEllipse(&kb, kx, r.Y + 3.0f * sc, knobD, knobD);
}

void drawSlider(Graphics& g, const App& a, int id) {
    const SliderDef* def = sliderDef(id);
    const Ctrl& c = a.ctrls[id];
    if (!def || c.type != CT_Slider) return;
    float sc = a.s;
    float v = sliderValue(a, id);
    float t = (v - def->minV) / (def->maxV - def->minV);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    bool disabled = false;
    if (id != C_MonitorVol) {
        switch (id) {
            case C_SldRnnoise: disabled = !a.params.rnnoiseEnable; break;
            case C_SldSpectral: disabled = !a.params.spectralEnable || !a.hasProfile; break;
            case C_SldLow: case C_SldMud: case C_SldHarsh: case C_SldAir: disabled = !a.params.eqEnable; break;
            case C_SldDeessThr: case C_SldDeessRatio: disabled = !a.params.deesserEnable; break;
            case C_SldWarmth: disabled = !a.params.warmthEnable; break;
            case C_SldGateThr: disabled = !a.params.gateEnable; break;
            case C_SldCompThr: case C_SldCompRatio: case C_SldCompMakeup: disabled = !a.params.compEnable; break;
            default: break;
        }
    }
    float rowTop = c.rect.Y + 4.0f * sc;
    float labelY = rowTop;
    float trackY = rowTop + 30.0f * sc;
    bool compact = (id == C_MonitorVol);
    if (!compact) {
        drawText(g, def->label, a.fLabel, disabled ? kDim : kText, RectF(c.trackX, labelY, c.trackW * 0.72f, 22.0f * sc), AL_LEFT, AV_MIDDLE);
    }
    drawText(g, formatValue(*def, v), a.fValue, disabled ? kDim : kMuted, RectF(c.trackX, labelY, c.trackW, 22.0f * sc), AL_RIGHT, AV_MIDDLE);

    float trackH = 6.0f * sc;
    RectF track(c.trackX, trackY - trackH * 0.5f, c.trackW, trackH);
    fillRound(g, track, trackH * 0.5f, kTrack);
    float knobX = c.trackX + t * c.trackW;
    if (knobX > c.trackX + 1.0f) {
        RectF fillRect(c.trackX, trackY - trackH * 0.5f, knobX - c.trackX, trackH);
        fillRound(g, fillRect, trackH * 0.5f, disabled ? Color(110, 56, 189, 248) : kAccent);
    }
    float kd = 18.0f * sc;
    bool hot = (a.hoverId == id || a.dragId == id);
    if (!disabled && hot) {
        SolidBrush glow(Color(60, 56, 189, 248));
        g.FillEllipse(&glow, knobX - kd * 0.5f - 5.0f * sc, trackY - kd * 0.5f - 5.0f * sc, kd + 10.0f * sc, kd + 10.0f * sc);
    }
    SolidBrush kb(disabled ? Color(255, 86, 98, 112) : Color(255, 255, 255, 255));
    g.FillEllipse(&kb, knobX - kd * 0.5f, trackY - kd * 0.5f, kd, kd);
}

void drawButton(Graphics& g, const RectF& r, const std::wstring& text, Font* font, const Color& fill, const Color& border,
                const Color& textColor, bool hovered) {
    Color f = fill;
    if (hovered) f = Color(255, std::min(255, static_cast<int>(fill.GetR()) + 16), std::min(255, static_cast<int>(fill.GetG()) + 16), std::min(255, static_cast<int>(fill.GetB()) + 16));
    fillRound(g, r, 11.0f * g_app->s, f);
    if (border.GetA() > 0) strokeRound(g, r, 11.0f * g_app->s, border, 1.0f);
    drawText(g, text, font, textColor, r, AL_CENTER, AV_MIDDLE);
}

void drawMeterRow(Graphics& g, const App& a, float x, float y, float w, const std::wstring& label, float rmsDb, float peakDb, const Color& color) {
    float sc = a.s;
    drawText(g, label, a.fTiny, kMuted, RectF(x, y, 62.0f * sc, 20.0f * sc), AL_LEFT, AV_MIDDLE);
    float barX = x + 64.0f * sc;
    float barW = w - 64.0f * sc - 86.0f * sc;
    RectF bar(barX, y + 4.0f * sc, barW, 12.0f * sc);
    fillRound(g, bar, 6.0f * sc, Color(255, 30, 38, 49));
    auto dbToT = [](float db) {
        float t = (db + 60.0f) / 60.0f;
        return t < 0 ? 0.0f : (t > 1 ? 1.0f : t);
    };
    float tr = dbToT(rmsDb);
    float tp = dbToT(peakDb);
    if (tr > 0.004f) {
        Color c = peakDb > -1.0f ? kRed : color;
        fillRound(g, RectF(bar.X, bar.Y, bar.Width * tr, bar.Height), 6.0f * sc, c);
    }
    if (tp > 0.004f) {
        float px = bar.X + bar.Width * tp;
        Pen pen(Color(255, 240, 246, 252), 2.0f * sc);
        g.DrawLine(&pen, px, bar.Y - 3.0f * sc, px, bar.Y + bar.Height + 3.0f * sc);
    }
    std::wstring val = rmsDb <= -110.0f ? L"-inf dB" : fmt(L"%.1f dB", rmsDb);
    drawText(g, val, a.fValue, rmsDb <= -110.0f ? kDim : kText, RectF(x + w - 82.0f * sc, y, 82.0f * sc, 20.0f * sc), AL_RIGHT, AV_MIDDLE);
}

void drawSpectrum(Graphics& g, const App& a) {
    const RectF& card = a.rSpecCard;
    drawCard(g, card, L"SPECTRUM");
    const RectF& plot = a.rSpecPlot;
    float sc = a.s;
    const int dbTicks[] = {-90, -60, -30, 0};
    for (int dbv : dbTicks) {
        float t = (dbv + 90.0f) / 90.0f;
        float y = plot.Y + plot.Height * (1.0f - t);
        Pen pen(Color(255, 30, 38, 49), 1.0f);
        g.DrawLine(&pen, plot.X, y, plot.X + plot.Width, y);
        drawText(g, fmt(L"%d", dbv), a.fTiny, kDim, RectF(plot.X - 40.0f * sc, y - 9.0f * sc, 32.0f * sc, 18.0f * sc), AL_RIGHT, AV_MIDDLE);
    }
    const int freqs[] = {100, 1000, 10000};
    const wchar_t* fLabels[] = {L"100", L"1k", L"10k"};
    for (int i = 0; i < 3; ++i) {
        float t = std::log(static_cast<float>(freqs[i]) / 20.0f) / std::log(20000.0f / 20.0f);
        float x = plot.X + plot.Width * t;
        Pen pen(Color(255, 30, 38, 49), 1.0f);
        g.DrawLine(&pen, x, plot.Y, x, plot.Y + plot.Height);
        drawText(g, fLabels[i], a.fTiny, kDim, RectF(x - 22.0f * sc, plot.Y + plot.Height + 5.0f * sc, 44.0f * sc, 18.0f * sc), AL_CENTER, AV_MIDDLE);
    }
    if (!a.running) {
        drawText(g, L"Tekan Start untuk melihat spektrum", a.fSmall, kDim, plot, AL_CENTER, AV_MIDDLE);
        return;
    }
    int bands = a.snap.spectrumBands;
    if (bands <= 1 || bands > 64) return;
    auto dbToY = [&](float db) {
        float t = (db + 90.0f) / 90.0f;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        return plot.Y + plot.Height * (1.0f - t);
    };
    auto drawCurve = [&](const float* data, const Color& lineColor, bool fill) {
        std::vector<PointF> pts;
        pts.reserve(bands);
        for (int b = 0; b < bands; ++b) {
            float f = SpectrumAnalyzer::bandFrequency(b, bands);
            float t = std::log(f / 20.0f) / std::log(20000.0f / 20.0f);
            pts.push_back(PointF(plot.X + plot.Width * t, dbToY(data[b])));
        }
        if (fill && pts.size() > 1) {
            std::vector<PointF> poly = pts;
            poly.push_back(PointF(pts.back().X, plot.Y + plot.Height));
            poly.push_back(PointF(pts.front().X, plot.Y + plot.Height));
            SolidBrush fb(Color(44, lineColor.GetR(), lineColor.GetG(), lineColor.GetB()));
            g.FillPolygon(&fb, poly.data(), static_cast<INT>(poly.size()));
        }
        Pen pen(lineColor, fill ? 2.4f * sc : 1.6f * sc);
        g.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
    };
    drawCurve(a.snap.spectrumIn, Color(160, 126, 140, 156), false);
    drawCurve(a.snap.spectrumOut, kAccent, true);
    float lx = card.X + card.Width - 132.0f * sc;
    float ly = card.Y + 13.0f * sc;
    Pen pIn(Color(255, 126, 140, 156), 1.8f * sc);
    g.DrawLine(&pIn, lx, ly + 9.0f * sc, lx + 16.0f * sc, ly + 9.0f * sc);
    drawText(g, L"Input", a.fTiny, kMuted, RectF(lx + 20.0f * sc, ly, 40.0f * sc, 18.0f * sc), AL_LEFT, AV_MIDDLE);
    Pen pOut(kAccent, 2.2f * sc);
    g.DrawLine(&pOut, lx + 60.0f * sc, ly + 9.0f * sc, lx + 76.0f * sc, ly + 9.0f * sc);
    drawText(g, L"Output", a.fTiny, kAccent, RectF(lx + 80.0f * sc, ly, 50.0f * sc, 18.0f * sc), AL_LEFT, AV_MIDDLE);
}

void drawLevelCard(Graphics& g, const App& a) {
    const RectF& card = a.rLevelCard;
    drawCard(g, card, L"LEVEL");
    float sc = a.s;
    float x = card.X + 20.0f * sc;
    float w = card.Width - 40.0f * sc;
    float y = card.Y + 44.0f * sc;
    drawMeterRow(g, a, x, y, w, L"INPUT", a.snap.inRmsDb, a.snap.inPeakDb, Color(255, 126, 140, 156));
    y += 28.0f * sc;
    drawMeterRow(g, a, x, y, w, L"OUTPUT", a.snap.outRmsDb, a.snap.outPeakDb, kAccent);
    y += 30.0f * sc;
    float gr = std::max(a.snap.grCompDb, std::max(a.snap.grDeessDb, a.snap.grLimitDb));
    drawText(g, L"GR", a.fTiny, kMuted, RectF(x, y, 62.0f * sc, 20.0f * sc), AL_LEFT, AV_MIDDLE);
    float barX = x + 64.0f * sc;
    float barW = w - 64.0f * sc - 86.0f * sc;
    RectF bar(barX, y + 4.0f * sc, barW, 12.0f * sc);
    fillRound(g, bar, 6.0f * sc, Color(255, 30, 38, 49));
    float t = gr / 12.0f;
    if (t > 1) t = 1;
    if (t > 0.004f) fillRound(g, RectF(bar.X, bar.Y, bar.Width * t, bar.Height), 6.0f * sc, kAmber);
    drawText(g, fmt(L"-%.1f dB", gr), a.fValue, gr > 0.05f ? kAmber : kDim, RectF(x + w - 82.0f * sc, y, 82.0f * sc, 20.0f * sc), AL_RIGHT, AV_MIDDLE);
    y += 32.0f * sc;
    bool speech = a.snap.vad > 0.5f && a.snap.inRmsDb > -60.0f;
    RectF pill(x, y, 96.0f * sc, 28.0f * sc);
    fillRound(g, pill, 14.0f * sc, speech ? Color(46, 52, 211, 153) : Color(255, 30, 38, 49));
    strokeRound(g, pill, 14.0f * sc, speech ? kGreen : kCardBorder, 1.0f);
    drawText(g, speech ? L"BICARA" : L"HENING", a.fPill, speech ? kGreen : kMuted, pill, AL_CENTER, AV_MIDDLE);
    float red = a.snap.noiseReductionDb;
    drawText(g, fmt(L"-%.1f dB noise", red), a.fValue, kMuted, RectF(x + 106.0f * sc, y, w - 106.0f * sc, 28.0f * sc), AL_RIGHT, AV_MIDDLE);
}

void drawPresetCard(Graphics& g, const App& a) {
    const RectF& card = a.rPresetCard;
    drawCard(g, card, L"PRESET");
    float sc = a.s;
    const auto& ps = presets();
    int ids[4] = {C_PresetStudio, C_PresetPodcast, C_PresetNoise, C_PresetRecording};
    for (int i = 0; i < 4; ++i) {
        const RectF& r = a.rPresetPills[i];
        bool selected = (i < static_cast<int>(ps.size())) && (a.presetId == ps[i].id);
        bool hovered = a.hoverId == ids[i];
        Color fill = selected ? Color(44, 56, 189, 248) : (hovered ? Color(255, 32, 40, 52) : Color(255, 27, 33, 43));
        fillRound(g, r, 10.0f * sc, fill);
        strokeRound(g, r, 10.0f * sc, selected ? kAccent : kCardBorder, selected ? 1.5f : 1.0f);
        drawText(g, i < static_cast<int>(ps.size()) ? utf8ToWide(ps[i].name) : L"", a.fBtnSmall, selected ? kAccent : kText, r, AL_CENTER, AV_MIDDLE);
    }
    std::wstring tag;
    if (a.presetId == "custom") tag = L"Custom - atur sendiri";
    else {
        const Preset* p = findPreset(a.presetId);
        if (p) tag = utf8ToWide(p->tagline);
    }
    drawText(g, tag, a.fSmall, a.presetId == "custom" ? kAmber : kMuted, RectF(card.X + 20.0f * sc, card.Y + 144.0f * sc, card.Width - 40.0f * sc, 20.0f * sc), AL_LEFT, AV_MIDDLE);
}

void drawMicIcon(Graphics& g, float cx, float cy, float sc, const Color& c) {
    Pen pen(c, 1.8f * sc);
    SolidBrush br(c);
    g.DrawArc(&pen, cx - 6.0f * sc, cy - 8.0f * sc, 12.0f * sc, 14.0f * sc, 0.0f, 180.0f);
    g.FillEllipse(&br, cx - 2.6f * sc, cy - 10.0f * sc, 5.2f * sc, 11.0f * sc);
    g.DrawLine(&pen, cx, cy + 6.0f * sc, cx, cy + 10.0f * sc);
    g.DrawLine(&pen, cx - 4.0f * sc, cy + 10.0f * sc, cx + 4.0f * sc, cy + 10.0f * sc);
}

void drawSpeakerIcon(Graphics& g, float cx, float cy, float sc, const Color& c) {
    Pen pen(c, 1.8f * sc);
    SolidBrush br(c);
    PointF pts[4] = {PointF(cx - 9.0f * sc, cy - 3.0f * sc), PointF(cx - 5.0f * sc, cy - 3.0f * sc),
                     PointF(cx, cy - 7.0f * sc), PointF(cx, cy + 7.0f * sc)};
    g.FillPolygon(&br, pts, 4);
    g.FillRectangle(&br, cx - 9.0f * sc, cy - 3.0f * sc, 5.0f * sc, 6.0f * sc);
    g.DrawArc(&pen, cx - 3.0f * sc, cy - 5.0f * sc, 10.0f * sc, 10.0f * sc, -55.0f, 110.0f);
    g.DrawArc(&pen, cx - 3.0f * sc, cy - 8.5f * sc, 15.0f * sc, 17.0f * sc, -50.0f, 100.0f);
}

void drawControlBar(Graphics& g, const App& a) {
    float sc = a.s;
    auto drawDropdown = [&](int id, const RectF& r, const std::wstring& text, bool open, bool isMic) {
        bool hovered = a.hoverId == id;
        fillRound(g, r, 11.0f * sc, hovered || open ? kCardHi : kField);
        strokeRound(g, r, 11.0f * sc, open ? kAccent : kCardBorder, 1.0f);
        if (isMic) drawMicIcon(g, r.X + 24.0f * sc, r.Y + r.Height * 0.5f, sc, kMuted);
        else drawSpeakerIcon(g, r.X + 24.0f * sc, r.Y + r.Height * 0.5f, sc, kMuted);
        drawText(g, text, a.fLabel, kText, RectF(r.X + 44.0f * sc, r.Y, r.Width - 76.0f * sc, r.Height), AL_LEFT, AV_MIDDLE);
        float cx = r.X + r.Width - 20.0f * sc;
        float cy = r.Y + r.Height * 0.5f;
        Pen pen(kMuted, 1.8f * sc);
        g.DrawLine(&pen, cx - 5.0f * sc, cy - 2.5f * sc, cx, cy + 3.0f * sc);
        g.DrawLine(&pen, cx, cy + 3.0f * sc, cx + 5.0f * sc, cy - 2.5f * sc);
    };
    std::wstring micName = (!a.caps.empty() && a.capSel >= 0 && a.capSel < static_cast<int>(a.caps.size())) ? a.caps[a.capSel].name : L"(tidak ada mic)";
    std::wstring outName = (!a.rends.empty() && a.outSel >= 0 && a.outSel < static_cast<int>(a.rends.size())) ? a.rends[a.outSel].name : L"(tidak ada output)";
    drawDropdown(C_DropMic, a.rDropMic, micName, a.openDropdown == C_DropMic, true);
    drawDropdown(C_DropOut, a.rDropOut, outName, a.openDropdown == C_DropOut, false);

    drawToggle(g, a.rMonitor, a.monitorOn, a.hoverId == C_Monitor, false);
    drawText(g, L"Monitor", a.fLabel, kText, RectF(a.rMonitor.X + a.rMonitor.Width + 8.0f * sc, a.rMonitor.Y - 12.0f * sc, 74.0f * sc, a.rMonitor.Height + 24.0f * sc), AL_LEFT, AV_MIDDLE);
    drawSlider(g, a, C_MonitorVol);

    {
        const RectF& r = a.rBypass;
        bool active = a.bypassHeld;
        fillRound(g, r, 11.0f * sc, active ? Color(64, 251, 191, 36) : kField);
        strokeRound(g, r, 11.0f * sc, active ? kAmber : kCardBorder, 1.0f);
        drawText(g, active ? L"BYPASS" : L"Bypass", a.fBtnSmall, active ? kAmber : kText, r, AL_CENTER, AV_MIDDLE);
    }
    {
        const RectF& r = a.rRecord;
        bool rec = a.running && a.snap.recording;
        fillRound(g, r, 11.0f * sc, rec ? Color(64, 248, 113, 113) : kField);
        strokeRound(g, r, 11.0f * sc, rec ? kRed : kCardBorder, 1.0f);
        std::wstring label = L"● Rekam";
        if (rec) {
            int secs = static_cast<int>(a.snap.recordSeconds);
            label = fmt(L"■ %d:%02d", secs / 60, secs % 60);
        }
        drawText(g, label, a.fBtnSmall, rec ? kRed : (a.running ? kText : kDim), r, AL_CENTER, AV_MIDDLE);
    }
}

void drawDropdownPopup(Graphics& g, const App& a) {
    if (a.openDropdown == C_None) return;
    float sc = a.s;
    const auto& list = (a.openDropdown == C_DropMic) ? a.caps : a.rends;
    int sel = (a.openDropdown == C_DropMic) ? a.capSel : a.outSel;
    RectF r = a.ddPopup;
    fillRound(g, r, 11.0f * sc, Color(255, 26, 32, 42));
    strokeRound(g, r, 11.0f * sc, Color(255, 64, 88, 112), 1.0f);
    for (size_t i = 0; i < list.size() && i < a.ddItemRects.size(); ++i) {
        const RectF& ir = a.ddItemRects[i];
        if (static_cast<int>(i) == a.ddHover) fillRound(g, RectF(ir.X + 5.0f * sc, ir.Y + 2.0f * sc, ir.Width - 10.0f * sc, ir.Height - 4.0f * sc), 8.0f * sc, Color(255, 40, 51, 66));
        drawText(g, list[i].name + (list[i].isDefault ? L"  (default)" : L""), a.fLabel, static_cast<int>(i) == sel ? kAccent : kText,
                 RectF(ir.X + 14.0f * sc, ir.Y, ir.Width - 28.0f * sc, ir.Height), AL_LEFT, AV_MIDDLE);
    }
}

void drawMoreMenu(Graphics& g, const App& a) {
    if (!a.moreMenuOpen) return;
    float sc = a.s;
    auto items = moreItems(a);
    if (items.size() != a.moreItemRects.size()) return;
    const RectF& r = a.rMoreMenu;
    fillRound(g, r, 12.0f * sc, Color(255, 26, 32, 42));
    strokeRound(g, r, 12.0f * sc, Color(255, 64, 88, 112), 1.0f);
    SolidBrush sep(Color(255, 40, 49, 62));
    g.FillRectangle(&sep, r.X + 14.0f * sc, a.moreItemRects.back().Y - 4.0f * sc, r.Width - 28.0f * sc, 1.0f);
    for (size_t i = 0; i < items.size(); ++i) {
        const MoreItem& it = items[i];
        const RectF& ir = a.moreItemRects[i];
        if (it.info) {
            drawTextPath(g, it.label, a.fTiny, kDim, RectF(ir.X + 12.0f * sc, ir.Y, ir.Width - 24.0f * sc, ir.Height), AL_LEFT, AV_MIDDLE);
            continue;
        }
        bool hover = static_cast<int>(i) == a.moreHover;
        if (hover) fillRound(g, RectF(ir.X, ir.Y + 2.0f * sc, ir.Width, ir.Height - 4.0f * sc), 8.0f * sc, Color(255, 40, 51, 66));
        Color col = it.danger ? kRed : kText;
        float textW = ir.Width - (it.toggle ? 70.0f * sc : 24.0f * sc);
        drawText(g, it.label, a.fLabel, col, RectF(ir.X + 12.0f * sc, ir.Y, textW, ir.Height), AL_LEFT, AV_MIDDLE);
        if (it.toggle) {
            RectF tr(ir.X + ir.Width - 12.0f * sc - 44.0f * sc, ir.Y + (ir.Height - 24.0f * sc) * 0.5f, 44.0f * sc, 24.0f * sc);
            drawToggle(g, tr, a.autoStart, hover, false);
        }
    }
}

void drawHeader(Graphics& g, const App& a) {
    float sc = a.s;
    // subtle top gradient
    LinearGradientBrush topGrad(PointF(0, 0), PointF(0, 74.0f * sc), Color(255, 18, 23, 31), kBg);
    g.FillRectangle(&topGrad, 0.0f, 0.0f, static_cast<float>(a.clientW), 74.0f * sc);

    float cx = 48.0f * sc;
    float cy = 36.0f * sc;
    SolidBrush logoBg(Color(255, 25, 36, 49));
    g.FillEllipse(&logoBg, cx - 20.0f * sc, cy - 20.0f * sc, 40.0f * sc, 40.0f * sc);
    Pen logoPen(kAccent, 2.4f * sc);
    float heights[5] = {7, 15, 23, 15, 7};
    for (int i = 0; i < 5; ++i) {
        float bx = cx - 11.0f * sc + i * 5.5f * sc;
        float h = heights[i] * sc * 0.5f;
        g.DrawLine(&logoPen, bx, cy - h, bx, cy + h);
    }
    drawText(g, L"MicClean", a.fTitle, kText, RectF(80.0f * sc, 12.0f * sc, 300.0f * sc, 48.0f * sc), AL_LEFT, AV_MIDDLE);

    // Status pill
    const RectF& pill = a.rStatusPill;
    Color pillColor = a.calibrating ? kAmber : (a.running ? kGreen : kMuted);
    fillRound(g, pill, pill.Height * 0.5f, Color(30, pillColor.GetR(), pillColor.GetG(), pillColor.GetB()));
    strokeRound(g, pill, pill.Height * 0.5f, Color(120, pillColor.GetR(), pillColor.GetG(), pillColor.GetB()), 1.0f);
    SolidBrush dot(pillColor);
    float dr = 4.5f * sc;
    g.FillEllipse(&dot, pill.X + 15.0f * sc, pill.Y + pill.Height * 0.5f - dr, dr * 2, dr * 2);
    std::wstring stText = a.calibrating ? fmt(L"KALIBRASI %d%%", static_cast<int>(a.snap.calibrateProgress * 100.0f + 0.5f)) : (a.running ? L"LIVE" : L"STOPPED");
    drawText(g, stText, a.fPill, pillColor, RectF(pill.X + 28.0f * sc, pill.Y, pill.Width - 36.0f * sc, pill.Height), AL_LEFT, AV_MIDDLE);

    drawButton(g, a.rCalibrate, a.calibrating ? L"Kalibrasi..." : L"Kalibrasi Ruangan", a.fBtnSmall, kField, kCardBorder,
               a.calibrating ? kAmber : kText, a.hoverId == C_Calibrate);
    if (a.running) {
        drawButton(g, a.rStartStop, L"Stop", a.fBtn, Color(255, 64, 34, 42), Color(255, 248, 113, 113), kRed, a.hoverId == C_StartStop);
    } else {
        drawButton(g, a.rStartStop, L"Start", a.fBtn, kAccent, Color(0, 0, 0, 0), Color(255, 8, 20, 28), a.hoverId == C_StartStop);
    }

    // Window buttons
    auto drawWinBtn = [&](const RectF& r, bool close) {
        bool hovered = a.hoverId == (close ? C_Close : C_Minimize);
        if (hovered) fillRound(g, r, 8.0f * sc, close ? Color(255, 220, 60, 60) : Color(255, 40, 49, 62));
        Pen pen(hovered ? kText : kMuted, 1.8f * sc);
        float mx = r.X + r.Width * 0.5f;
        float my = r.Y + r.Height * 0.5f;
        if (close) {
            g.DrawLine(&pen, mx - 5.0f * sc, my - 5.0f * sc, mx + 5.0f * sc, my + 5.0f * sc);
            g.DrawLine(&pen, mx + 5.0f * sc, my - 5.0f * sc, mx - 5.0f * sc, my + 5.0f * sc);
        } else {
            g.DrawLine(&pen, mx - 6.0f * sc, my, mx + 6.0f * sc, my);
        }
    };
    // More button (three dots)
    {
        const RectF& r = a.rMore;
        bool hovered = a.hoverId == C_More || a.moreMenuOpen;
        if (hovered) fillRound(g, r, 8.0f * sc, Color(255, 40, 49, 62));
        SolidBrush dot(hovered ? kText : kMuted);
        float mx = r.X + r.Width * 0.5f;
        float my = r.Y + r.Height * 0.5f;
        for (int i = -1; i <= 1; ++i) {
            g.FillEllipse(&dot, mx + i * 7.0f * sc - 2.0f * sc, my - 2.0f * sc, 4.0f * sc, 4.0f * sc);
        }
    }
    drawWinBtn(a.rMin, false);
    drawWinBtn(a.rClose, true);
}

void paintApp(Graphics& g, const App& a) {
    float sc = a.s;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    SolidBrush bg(kBg);
    g.FillRectangle(&bg, 0, 0, a.clientW, a.clientH);

    drawHeader(g, a);
    drawControlBar(g, a);
    drawSpectrum(g, a);
    drawLevelCard(g, a);
    drawPresetCard(g, a);

    // Status line
    if (!a.statusMsg.empty()) {
        if (a.statusDetail.empty()) {
            drawText(g, a.statusMsg, a.fSmall, a.statusColor, a.rStatusLine, AL_LEFT, AV_MIDDLE);
        } else {
            RectF r1(a.rStatusLine.X, a.rStatusLine.Y + 2.0f * sc, a.rStatusLine.Width, 24.0f * sc);
            RectF r2(a.rStatusLine.X, a.rStatusLine.Y + 26.0f * sc, a.rStatusLine.Width, 20.0f * sc);
            drawText(g, a.statusMsg, a.fSmall, a.statusColor, r1, AL_LEFT, AV_MIDDLE);
            drawTextPath(g, a.statusDetail, a.fTiny, kMuted, r2, AL_LEFT, AV_MIDDLE);
        }
    }

    // Noise suppression card
    {
        const RectF& card = a.rCardNoise;
        drawCard(g, card, L"NOISE SUPPRESSION");
        float padX = 20.0f * sc;
        drawText(g, L"RNNoise", a.fStage, a.params.rnnoiseEnable ? kText : kMuted, RectF(card.X + padX, card.Y + 42.0f * sc, 200.0f * sc, 24.0f * sc), AL_LEFT, AV_MIDDLE);
        drawToggle(g, a.ctrls[C_TogRnnoise].rect, a.params.rnnoiseEnable, a.hoverId == C_TogRnnoise, false);
        drawSlider(g, a, C_SldRnnoise);
        bool specOn = a.params.spectralEnable && a.hasProfile;
        drawText(g, L"Spectral Floor", a.fStage, specOn ? kText : kMuted, RectF(card.X + padX, card.Y + 132.0f * sc, 220.0f * sc, 24.0f * sc), AL_LEFT, AV_MIDDLE);
        if (!a.hasProfile) {
            SolidBrush dot(kAmber);
            g.FillEllipse(&dot, card.X + padX + 132.0f * sc, card.Y + 140.0f * sc, 8.0f * sc, 8.0f * sc);
        }
        drawToggle(g, a.ctrls[C_TogSpectral].rect, a.params.spectralEnable, a.hoverId == C_TogSpectral, false);
        drawSlider(g, a, C_SldSpectral);
    }
    // EQ card
    {
        const RectF& card = a.rCardEq;
        drawCard(g, card, L"STUDIO EQ");
        drawToggle(g, a.ctrls[C_TogEq].rect, a.params.eqEnable, a.hoverId == C_TogEq, false);
        drawSlider(g, a, C_SldLow);
        drawSlider(g, a, C_SldMud);
        drawSlider(g, a, C_SldHarsh);
        drawSlider(g, a, C_SldAir);
    }
    // De-esser card
    {
        const RectF& card = a.rCardDeess;
        drawCard(g, card, L"DE-ESSER");
        drawToggle(g, a.ctrls[C_TogDeess].rect, a.params.deesserEnable, a.hoverId == C_TogDeess, false);
        drawSlider(g, a, C_SldDeessThr);
        drawSlider(g, a, C_SldDeessRatio);
    }
    // Warmth card
    {
        const RectF& card = a.rCardWarm;
        drawCard(g, card, L"WARMTH");
        drawToggle(g, a.ctrls[C_TogWarmth].rect, a.params.warmthEnable, a.hoverId == C_TogWarmth, false);
        drawSlider(g, a, C_SldWarmth);
    }
    // Gate card
    {
        const RectF& card = a.rCardGate;
        drawCard(g, card, L"NOISE GATE");
        drawToggle(g, a.ctrls[C_TogGate].rect, a.params.gateEnable, a.hoverId == C_TogGate, false);
        drawSlider(g, a, C_SldGateThr);
    }
    // Compressor card
    {
        const RectF& card = a.rCardComp;
        drawCard(g, card, L"COMPRESSOR");
        drawToggle(g, a.ctrls[C_TogComp].rect, a.params.compEnable, a.hoverId == C_TogComp, false);
        drawSlider(g, a, C_SldCompThr);
        drawSlider(g, a, C_SldCompRatio);
        drawSlider(g, a, C_SldCompMakeup);
    }
    // Limiter & gain card
    {
        const RectF& card = a.rCardGain;
        drawCard(g, card, L"LIMITER & GAIN");
        drawSlider(g, a, C_SldInGain);
        drawSlider(g, a, C_SldOutGain);
    }

    drawDropdownPopup(g, a);
    drawMoreMenu(g, a);
}

// ---------- input handling ----------
int hitTest(const App& a, float x, float y) {
    if (a.moreMenuOpen) {
        auto items = moreItems(a);
        for (size_t i = 0; i < a.moreItemRects.size() && i < items.size(); ++i) {
            if (a.moreItemRects[i].Contains(x, y)) return items[i].info ? 1999 : 2000 + static_cast<int>(i);
        }
        if (a.rMoreMenu.Contains(x, y)) return 1999;
    }
    if (a.openDropdown != C_None) {
        for (size_t i = 0; i < a.ddItemRects.size(); ++i) {
            if (a.ddItemRects[i].Contains(x, y)) return 1000 + static_cast<int>(i);
        }
    }
    for (int id = 1; id < C_Count; ++id) {
        const Ctrl& c = a.ctrls[id];
        if (c.type == 0) continue;
        RectF r = c.rect;
        if (c.type == CT_Toggle) { r.X -= 6.0f * a.s; r.Y -= 6.0f * a.s; r.Width += 12.0f * a.s; r.Height += 12.0f * a.s; }
        if (c.type == CT_Slider) { r.Y -= 2.0f * a.s; r.Height += 4.0f * a.s; }
        if (r.Contains(x, y)) return id;
    }
    if (!a.statusLink.empty() && a.rStatusLine.Contains(x, y)) return 2500;
    return C_None;
}

void setSliderFromMouse(App& a, int id, float x) {
    const Ctrl& c = a.ctrls[id];
    const SliderDef* d = sliderDef(id);
    if (!d || c.trackW <= 0.0f) return;
    float t = (x - c.trackX) / c.trackW;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    float v = d->minV + t * (d->maxV - d->minV);
    setSliderValue(a, id, v);
}

void openDropdownFor(App& a, int id) {
    a.openDropdown = id;
    a.ddHover = -1;
    const Ctrl& c = a.ctrls[id];
    const auto& list = (id == C_DropMic) ? a.caps : a.rends;
    float sc = a.s;
    float itemH = 36.0f * sc;
    float h = static_cast<float>(std::max<size_t>(1, list.size())) * itemH + 10.0f * sc;
    RectF r(c.rect.X, c.rect.Y + c.rect.Height + 6.0f * sc, std::max(c.rect.Width, 300.0f * sc), h);
    a.ddPopup = r;
    a.ddItemRects.clear();
    for (size_t i = 0; i < list.size(); ++i) {
        a.ddItemRects.push_back(RectF(r.X + 5.0f * sc, r.Y + 5.0f * sc + i * itemH, r.Width - 10.0f * sc, itemH));
    }
}

void onMouseDown(App& a, float x, float y) {
    int hit = hitTest(a, x, y);
    if (a.moreMenuOpen) {
        if (hit >= 2000) {
            int idx = hit - 2000;
            auto items = moreItems(a);
            int action = (idx >= 0 && idx < static_cast<int>(items.size())) ? items[idx].action : MA_None;
            a.moreMenuOpen = false;
            a.moreHover = -1;
            runMoreAction(a, action);
            InvalidateRect(a.hwnd, nullptr, FALSE);
            return;
        }
        if (hit == C_More) {
            a.moreMenuOpen = false;
            a.moreHover = -1;
            InvalidateRect(a.hwnd, nullptr, FALSE);
            return;
        }
        a.moreMenuOpen = false;
        a.moreHover = -1;
        if (hit == 1999) {
            InvalidateRect(a.hwnd, nullptr, FALSE);
            return;
        }
    }
    if (a.openDropdown != C_None) {
        if (hit >= 1000) {
            int idx = hit - 1000;
            const auto& list = (a.openDropdown == C_DropMic) ? a.caps : a.rends;
            if (idx >= 0 && idx < static_cast<int>(list.size())) {
                bool changed = false;
                if (a.openDropdown == C_DropMic) { changed = a.capSel != idx; a.capSel = idx; }
                else { changed = a.outSel != idx; a.outSel = idx; }
                if (changed && a.running) {
                    a.engine.stop();
                    a.running = false;
                    startEngine(a);
                }
            }
            a.openDropdown = C_None;
            a.ddItemRects.clear();
            InvalidateRect(a.hwnd, nullptr, FALSE);
            return;
        }
        a.openDropdown = C_None;
        a.ddItemRects.clear();
    }
    if (hit == C_None) {
        // Start window drag from header area.
        if (a.rDragRegion.Contains(x, y)) {
            POINT cur;
            GetCursorPos(&cur);
            RECT wr;
            GetWindowRect(a.hwnd, &wr);
            a.draggingWindow = true;
            a.dragCursorStart = cur;
            a.dragWindowStart.x = wr.left;
            a.dragWindowStart.y = wr.top;
            SetCapture(a.hwnd);
        }
        InvalidateRect(a.hwnd, nullptr, FALSE);
        return;
    }
    if (hit == 2500) {
        openStatusLink(a);
        InvalidateRect(a.hwnd, nullptr, FALSE);
        return;
    }
    if (hit >= 1000) return;
    const Ctrl& c = a.ctrls[hit];
    switch (c.type) {
        case CT_WinButton:
            if (hit == C_Close) PostMessageW(a.hwnd, WM_CLOSE, 0, 0);
            else if (hit == C_Minimize) hideToTray(a);
            else if (hit == C_More) {
                a.moreMenuOpen = !a.moreMenuOpen;
                if (a.moreMenuOpen) layoutMoreMenu(a);
                a.moreHover = -1;
            }
            break;
        case CT_Slider:
            a.dragId = hit;
            setSliderFromMouse(a, hit, x);
            SetCapture(a.hwnd);
            break;
        case CT_Toggle:
            toggleControl(a, hit);
            break;
        case CT_Dropdown:
            openDropdownFor(a, hit);
            break;
        case CT_Preset: {
            int idx = -1;
            if (hit == C_PresetStudio) idx = 0;
            else if (hit == C_PresetPodcast) idx = 1;
            else if (hit == C_PresetNoise) idx = 2;
            else if (hit == C_PresetRecording) idx = 3;
            const auto& ps = presets();
            if (idx >= 0 && idx < static_cast<int>(ps.size())) applyPreset(a, ps[idx].id);
            break;
        }
        case CT_HoldButton:
            if (hit == C_Bypass) {
                a.bypassHeld = true;
                pushParams(a);
                setStatus(a, L"Bypass - mendengar suara asli", kAmber);
            }
            break;
        case CT_Button:
            if (hit == C_StartStop) toggleEngine(a);
            else if (hit == C_Calibrate) startCalibrationUi(a);
            else if (hit == C_Record) toggleRecord(a);
            break;
        default: break;
    }
    InvalidateRect(a.hwnd, nullptr, FALSE);
}

void onMouseMove(App& a, float x, float y, bool buttonsDown) {
    if (a.draggingWindow) {
        if (buttonsDown) {
            POINT cur;
            GetCursorPos(&cur);
            int nx = a.dragWindowStart.x + (cur.x - a.dragCursorStart.x);
            int ny = a.dragWindowStart.y + (cur.y - a.dragCursorStart.y);
            SetWindowPos(a.hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            a.draggingWindow = false;
        }
        return;
    }
    if (a.dragId != C_None && buttonsDown) {
        setSliderFromMouse(a, a.dragId, x);
        InvalidateRect(a.hwnd, nullptr, FALSE);
        return;
    }
    if (a.moreMenuOpen) {
        int mh = -1;
        for (size_t i = 0; i < a.moreItemRects.size(); ++i) {
            if (a.moreItemRects[i].Contains(x, y)) { mh = static_cast<int>(i); break; }
        }
        int nh = (hitTest(a, x, y) == C_More) ? C_More : C_None;
        if (mh != a.moreHover || nh != a.hoverId) {
            a.moreHover = mh;
            a.hoverId = nh;
            InvalidateRect(a.hwnd, nullptr, FALSE);
        }
        return;
    }
    int hit = hitTest(a, x, y);
    int newHover = hit >= 1000 ? C_None : hit;
    int newDdHover = hit >= 1000 ? hit - 1000 : -1;
    if (newHover != a.hoverId || newDdHover != a.ddHover) {
        a.hoverId = newHover;
        a.ddHover = newDdHover;
        InvalidateRect(a.hwnd, nullptr, FALSE);
    }
}

void onMouseUp(App& a) {
    if (a.draggingWindow) {
        a.draggingWindow = false;
        ReleaseCapture();
    }
    if (a.dragId != C_None) {
        a.dragId = C_None;
        ReleaseCapture();
        InvalidateRect(a.hwnd, nullptr, FALSE);
    }
    if (a.bypassHeld) {
        a.bypassHeld = false;
        pushParams(a);
        setStatus(a, L"Bypass dilepas - kembali ke suara bersih", kMuted);
        InvalidateRect(a.hwnd, nullptr, FALSE);
    }
}

void pollEngine(App& a) {
    EngineSnapshot snap = a.engine.snapshot();
    a.snap = snap;
    bool recNow = a.running && snap.recording;
    if (a.trayStateRunning != a.running || a.trayStateRec != recNow) {
        a.trayStateRunning = a.running;
        a.trayStateRec = recNow;
        updateTrayTip(a);
    }
    if (a.running && !snap.running && !snap.error.empty()) {
        a.running = false;
        setStatus(a, L"Mic error: " + snap.error, kRed);
    } else if (a.running && !snap.running && snap.framesProcessed > 0) {
        a.running = false;
        setStatus(a, L"Mic berhenti", kMuted);
    }
    if (a.calibrating) {
        NoiseProfile prof;
        float floorDb = 0.0f;
        if (a.engine.takeCalibrationResult(prof, floorDb)) {
            a.calibrating = false;
            if (prof.valid) {
                a.profile = prof;
                a.hasProfile = true;
                prof.save(wideToUtf8(a.calPath));
                float gate = clampf(floorDb + 8.0f, -60.0f, -35.0f);
                a.params.gateThresholdDb = gate;
                a.params.spectralEnable = true;
                pushParams(a);
                setStatus(a, fmt(L"Kalibrasi selesai - noise floor %.1f dBFS", floorDb), kGreen);
            } else {
                setStatus(a, L"Kalibrasi gagal - coba lagi", kRed);
            }
        } else if (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a.calStart).count() > 8000) {
            a.calibrating = false;
            setStatus(a, L"Kalibrasi timeout", kRed);
        }
    }
}

// ---------- window procedure ----------
LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    App* a = g_app;
    if (!a) return DefWindowProcW(hwnd, msg, wParam, lParam);
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            if (w > 0 && h > 0) {
                Bitmap bmp(w, h, PixelFormat32bppPARGB);
                Graphics g(&bmp);
                paintApp(g, *a);
                Graphics screen(hdc);
                screen.DrawImage(&bmp, 0, 0);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT: {
            Graphics g(reinterpret_cast<HDC>(wParam));
            paintApp(g, *a);
            return 0;
        }
        case WM_SIZE:
            a->clientW = LOWORD(lParam);
            a->clientH = HIWORD(lParam);
            layout(*a);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            a->dpi = HIWORD(wParam);
            a->s = static_cast<float>(a->dpi) / 96.0f;
            createFonts(*a);
            RECT* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout(*a);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float x = static_cast<float>(GET_X_LPARAM(lParam));
            float y = static_cast<float>(GET_Y_LPARAM(lParam));
            onMouseMove(*a, x, y, (wParam & MK_LBUTTON) != 0);
            if (a->dragId != C_None || a->draggingWindow) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (a->dragId == C_None && !a->draggingWindow) {
                a->hoverId = C_None;
                a->ddHover = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(hwnd);
            onMouseDown(*a, static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam)));
            return 0;
        case WM_LBUTTONUP:
            onMouseUp(*a);
            return 0;
        case WM_CAPTURECHANGED:
            if (a->dragId != C_None || a->draggingWindow) {
                a->dragId = C_None;
                a->draggingWindow = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case kTrayMsg: {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) showMainWindow(*a);
            else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) showTrayMenu(*a);
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                if (a->openDropdown != C_None || a->moreMenuOpen) {
                    a->openDropdown = C_None;
                    a->ddItemRects.clear();
                    a->moreMenuOpen = false;
                    a->moreHover = -1;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (wParam == VK_SPACE) {
                toggleEngine(*a);
            }
            return 0;
        case WM_TIMER:
            if (wParam == 1) {
                pollEngine(*a);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_CLOSE:
            saveSettings(*a);
            stopEngine(*a);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            removeTrayIcon(*a);
            if (a->trayIcon) {
                DestroyIcon(a->trayIcon);
                a->trayIcon = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

int runGui(HINSTANCE hInstance, int nCmdShow, bool startHidden, bool autoStartEngine) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    GdiplusStartupInput gdiIn;
    ULONG_PTR gdiToken = 0;
    GdiplusStartup(&gdiToken, &gdiIn, nullptr);

    static App app;
    g_app = &app;
    app.hInst = hInstance;
    app.params = presetParams("studio");

    app.caps = enumerateDevices(true);
    app.rends = enumerateDevices(false);
    for (size_t i = 0; i < app.caps.size(); ++i) if (app.caps[i].isDefault) app.capSel = static_cast<int>(i);
    for (size_t i = 0; i < app.rends.size(); ++i) if (app.rends[i].isDefault) app.outSel = static_cast<int>(i);
    loadSettings(app);
    app.autoStart = queryAutoStart();
    app.trayIcon = createAppIcon();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"MicCleanMainWindow";
    wc.hIcon = app.trayIcon ? app.trayIcon : LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);

    UINT dpi = GetDpiForSystem();
    app.dpi = dpi;
    app.s = static_cast<float>(dpi) / 96.0f;
    createFonts(app);

    int winW = static_cast<int>(1220 * app.s);
    int winH = static_cast<int>(900 * app.s);
    int screenW = GetSystemMetrics(SM_CXSCREEN), screenH = GetSystemMetrics(SM_CYSCREEN);
    int posX = std::max(0, (screenW - winW) / 2), posY = std::max(0, (screenH - winH) / 2 - 16);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"MicClean Studio", WS_POPUP, posX, posY, winW, winH,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) {
        GdiplusShutdown(gdiToken);
        return 1;
    }
    app.hwnd = hwnd;

    // Modern rounded borderless window on Windows 11 (with region fallback).
    DWORD corner = 2; // DWMWCP_ROUND
    HRESULT hrCorner = DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    if (FAILED(hrCorner)) {
        int rad = static_cast<int>(16 * app.s);
        HRGN rgn = CreateRoundRectRgn(0, 0, winW + 1, winH + 1, rad, rad);
        SetWindowRgn(hwnd, rgn, TRUE);
    }

    RECT cr;
    GetClientRect(hwnd, &cr);
    app.clientW = cr.right - cr.left;
    app.clientH = cr.bottom - cr.top;
    layout(app);
    SetTimer(hwnd, 1, 33, nullptr);
    addTrayIcon(app);
    if (startHidden) {
        if (autoStartEngine) {
            startEngine(app);
            updateTrayTip(app);
        }
    } else {
        ShowWindow(hwnd, nCmdShow);
        UpdateWindow(hwnd);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdiToken);
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return 0;
}

} // namespace mc
