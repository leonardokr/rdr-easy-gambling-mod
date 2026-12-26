#include "core/overlay_host.hpp"
#include "core/draw_primitives.hpp"

#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace {

using namespace Gdiplus;

const wchar_t* kOverlayClassName = L"RDR_EasyGambling_OverlayWnd";

/**
 * Window procedure for the click-through, non-activating overlay window.
 */
LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/**
 * Context passed to EnumGameWndProc while searching for the host game window.
 */
struct FindWndCtx {
    DWORD pid = 0;
    HWND bestHwnd = nullptr;
    long long bestArea = 0;
};

/**
 * EnumWindows callback selecting the largest visible non-layered window in the target process.
 */
BOOL CALLBACK EnumGameWndProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindWndCtx*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;

    LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_LAYERED)) return TRUE;

    RECT r{};
    if (!GetWindowRect(hwnd, &r)) return TRUE;
    long long w = r.right - r.left;
    long long h = r.bottom - r.top;
    if (w < 320 || h < 200) return TRUE;

    long long area = w * h;
    if (area > ctx->bestArea) {
        ctx->bestArea = area;
        ctx->bestHwnd = hwnd;
    }
    return TRUE;
}

}

OverlayHost::~OverlayHost() {
    shutdown();
}

bool OverlayHost::init() {
    GdiplusStartupInput gdiInput;
    if (GdiplusStartup(&m_gdiplusToken, &gdiInput, nullptr) != Ok) {
        return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kOverlayClassName;
    RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
    m_hwnd = CreateWindowExW(
        exStyle,
        kOverlayClassName,
        L"RDR Easy Gambling",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr,
        wc.hInstance,
        nullptr
    );

    return m_hwnd != nullptr;
}

void OverlayHost::shutdown() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    UnregisterClassW(kOverlayClassName, GetModuleHandleW(nullptr));
    if (m_gdiplusToken) {
        GdiplusShutdown(m_gdiplusToken);
        m_gdiplusToken = 0;
    }
    m_visible = false;
}

HWND OverlayHost::findGameWindow() const {
    FindWndCtx ctx;
    ctx.pid = GetCurrentProcessId();
    EnumWindows(EnumGameWndProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.bestHwnd;
}

void OverlayHost::hide() {
    if (m_hwnd && m_visible) {
        ShowWindow(m_hwnd, SW_HIDE);
        m_visible = false;
        m_lastStateHash = 0;
    }
}

uint64_t OverlayHost::computeCombinedHash(const IGamblingGame& activeGame, const ModConfig& cfg) const {
    uint64_t h = 0xCBF29CE484222325ULL;
    DrawPrimitives::hashMix(h, reinterpret_cast<uintptr_t>(&activeGame));
    for (char c : cfg.language) {
        DrawPrimitives::hashMix(h, static_cast<uint64_t>(static_cast<unsigned char>(c)));
    }
    for (char c : cfg.theme) {
        DrawPrimitives::hashMix(h, static_cast<uint64_t>(static_cast<unsigned char>(c)));
    }
    DrawPrimitives::hashMix(h, activeGame.stateHash(cfg));
    return h;
}

void OverlayHost::tick(
    const IGamblingGame* activeGame,
    const ModConfig& cfg,
    const I18n& i18n,
    const Theme& theme,
    bool forceRedraw)
{
    if (!m_hwnd) return;

    MSG msg;
    while (PeekMessageW(&msg, m_hwnd, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (!cfg.enabled || !activeGame) {
        hide();
        return;
    }

    HWND gameHwnd = findGameWindow();
    if (!gameHwnd || IsIconic(gameHwnd)) {
        hide();
        return;
    }

    HWND fg = GetForegroundWindow();
    if (fg != gameHwnd && fg != m_hwnd) {
        hide();
        return;
    }

    RECT gameRect{};
    if (!GetWindowRect(gameHwnd, &gameRect)) {
        hide();
        return;
    }

    uint64_t h = computeCombinedHash(*activeGame, cfg);
    bool rectChanged = (gameRect.left != m_lastGameRect.left || gameRect.top != m_lastGameRect.top ||
                        gameRect.right != m_lastGameRect.right || gameRect.bottom != m_lastGameRect.bottom);

    if (!m_visible || forceRedraw || rectChanged || h != m_lastStateHash) {
        renderToLayeredWindow(*activeGame, cfg, i18n, theme, gameRect);
        m_lastGameRect = gameRect;
        m_lastStateHash = h;
    } else if (m_visible) {
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOREDRAW);
    }
}

void OverlayHost::renderToLayeredWindow(
    const IGamblingGame& activeGame,
    const ModConfig& cfg,
    const I18n& i18n,
    const Theme& theme,
    const RECT& gameRect)
{
    int gameH = std::max(480, static_cast<int>(gameRect.bottom - gameRect.top));
    float s = std::clamp((static_cast<float>(gameH) / 1080.0f) * cfg.scale, 0.70f, 2.20f);

    bool hasConfigError = (!i18n.isLoaded() || !theme.isLoaded());
    float panelW = 436.0f * s;
    float panelH = 0.0f;
    if (hasConfigError) {
        panelH = (34.0f + 12.0f + 92.0f + 12.0f) * s;
    } else {
        activeGame.measurePanel(s, cfg, panelW, panelH);
    }

    int bmpW = std::max(1, static_cast<int>(std::ceil(panelW)));
    int bmpH = std::max(1, static_cast<int>(std::ceil(panelH)));

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bmpW;
    bmi.bmiHeader.biHeight = -bmpH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp) {
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(memDC, hBmp);
    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.Clear(Color(0, 0, 0, 0));

        if (hasConfigError) {
            const float pad = 12.0f * s;
            const float headerH = 34.0f * s;
            const float errH = 92.0f * s;

            std::wstring errText;
            if (!i18n.isLoaded()) errText += i18n.lastError();
            if (!theme.isLoaded()) {
                if (!errText.empty()) errText += L"\n";
                errText += theme.lastError();
            }

            SolidBrush panelBr(Color(245, 28, 14, 14));
            g.FillRectangle(&panelBr, 1.0f, 1.0f, panelW - 2.0f, panelH - 2.0f);
            Pen errPen(Color(255, 210, 64, 64), std::max(1.4f, 1.8f * s));
            g.DrawRectangle(&errPen, 1.0f, 1.0f, panelW - 2.0f, panelH - 2.0f);

            FontFamily uiFam(L"Segoe UI");
            Font titleFont(&uiFam, 13.0f * s, FontStyleBold, UnitPixel);
            Font bodyFont(&uiFam, 10.5f * s, FontStyleRegular, UnitPixel);
            SolidBrush titleBr(Color(255, 255, 196, 196));
            SolidBrush bodyBr(Color(255, 245, 245, 245));

            StringFormat sfLeft;
            sfLeft.SetAlignment(StringAlignmentNear);
            sfLeft.SetLineAlignment(StringAlignmentCenter);

            RectF tRc(pad, 4.0f * s, panelW - pad * 2.0f, headerH);
            g.DrawString(L"RDR Easy Gambling - Config Error", -1, &titleFont, tRc, &sfLeft, &titleBr);

            StringFormat sfWrap;
            sfWrap.SetAlignment(StringAlignmentNear);
            sfWrap.SetLineAlignment(StringAlignmentNear);
            RectF eRc(pad, headerH + 6.0f * s, panelW - pad * 2.0f, errH);
            g.DrawString(errText.c_str(), -1, &bodyFont, eRc, &sfWrap, &bodyBr);
        } else {
            activeGame.render(g, panelW, panelH, s, cfg, i18n, theme);
        }
    }

    int mx = static_cast<int>(cfg.marginX * s);
    int my = static_cast<int>(cfg.marginY * s);
    int posX = gameRect.left + mx;
    int posY = gameRect.top + my;

    if (cfg.anchor == "top-right") {
        posX = gameRect.right - bmpW - mx;
        posY = gameRect.top + my;
    } else if (cfg.anchor == "bottom-right") {
        posX = gameRect.right - bmpW - mx;
        posY = gameRect.bottom - bmpH - my;
    } else if (cfg.anchor == "bottom-left") {
        posX = gameRect.left + mx;
        posY = gameRect.bottom - bmpH - my;
    }

    POINT ptDst{ posX, posY };
    POINT ptSrc{ 0, 0 };
    SIZE  wndSize{ bmpW, bmpH };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(m_hwnd, screenDC, &ptDst, &wndSize, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    if (!m_visible || bmpW != m_lastWidth || bmpH != m_lastHeight) {
        SetWindowPos(m_hwnd, HWND_TOPMOST, posX, posY, bmpW, bmpH,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE);
        m_visible = true;
        m_lastWidth = bmpW;
        m_lastHeight = bmpH;
    } else {
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    }

    SelectObject(memDC, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(memDC);
    ReleaseDC(nullptr, screenDC);
}
