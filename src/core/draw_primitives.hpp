#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <string>

#include "core/card.hpp"
#include "core/theme.hpp"

/**
 * Shared GDI+ rendering primitives and hashing utilities used by all gambling game overlays.
 */
namespace DrawPrimitives {

/**
 * Converts a ThemeColor struct into a GDI+ Color object.
 */
inline Gdiplus::Color toGdiColor(const ThemeColor& c) {
    return Gdiplus::Color(c.a, c.r, c.g, c.b);
}

/**
 * Mixes a 64-bit value into a running hash accumulator.
 */
inline void hashMix(uint64_t& h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
}

/**
 * Draws the shared square-cornered panel background, border, header bar, title, and hotkey hint.
 */
void drawPanelFrame(
    Gdiplus::Graphics& g,
    float panelW,
    float panelH,
    float headerH,
    float pad,
    float scale,
    const ThemePalette& pal,
    const std::wstring& title,
    const std::wstring& hotkeyHint);

/**
 * Draws a vector playing-card suit icon (0=Clubs, 1=Diamonds, 2=Hearts, 3=Spades)
 * centered at (cx, cy) with the given radius and fill color.
 */
void drawSuitIcon(Gdiplus::Graphics& g, int suit, float cx, float cy, float r, Gdiplus::Color color);

/**
 * Renders a single square-cornered playing card styled with the active ThemePalette.
 */
void drawPlayingCard(
    Gdiplus::Graphics& g,
    const PlayingCard& card,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    bool isPeekCard = false);

/**
 * Renders a single square-cornered die face (pips 1..6) styled with the active ThemePalette.
 */
void drawDieFace(
    Gdiplus::Graphics& g,
    int pips,
    const ThemePalette& pal,
    float x,
    float y,
    float size,
    float scale,
    bool highlight = false);

/**
 * Renders an inline checkbox toggle row ([x] Label ... [F6]) styled with the active ThemePalette.
 */
void drawCheckboxRow(
    Gdiplus::Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    bool checked,
    const std::wstring& label,
    const std::wstring& shortcutBadge);

/**
 * Renders a square-cornered key prompt badge for Five Finger Fillet sequences.
 */
void drawKeyBadge(
    Gdiplus::Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float size,
    float scale,
    const std::wstring& keyText,
    Gdiplus::Color fillColor,
    Gdiplus::Color borderColor,
    bool isCurrent);

/**
 * Renders a horizontal progress or alignment bar with an optional highlighted target window
 * and marker needle. All values are normalized in [0.0, 1.0].
 */
void drawTargetMeter(
    Gdiplus::Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    float valueNorm,
    float zoneMinNorm,
    float zoneMaxNorm,
    bool inZone);

}
