#include "core/draw_primitives.hpp"

#include <algorithm>

namespace DrawPrimitives {

using namespace Gdiplus;

void drawPanelFrame(
    Graphics& g,
    float panelW,
    float panelH,
    float headerH,
    float pad,
    float scale,
    const ThemePalette& pal,
    const std::wstring& title,
    const std::wstring& hotkeyHint)
{
    SolidBrush panelBr(toGdiColor(pal.panelBg));
    g.FillRectangle(&panelBr, 1.0f, 1.0f, panelW - 2.0f, panelH - 2.0f);

    Pen outerPen(toGdiColor(pal.panelBorder), std::max(1.2f, 1.5f * scale));
    g.DrawRectangle(&outerPen, 1.0f, 1.0f, panelW - 2.0f, panelH - 2.0f);

    SolidBrush hdrBr(toGdiColor(pal.headerBg));
    g.FillRectangle(&hdrBr, 2.0f, 2.0f, panelW - 4.0f, headerH - 2.0f);

    Pen hdrLine(toGdiColor(pal.headerBorder), std::max(1.0f, 1.2f * scale));
    g.DrawLine(&hdrLine, 2.0f, headerH, panelW - 2.0f, headerH);

    FontFamily uiFam(L"Segoe UI");
    Font titleFont(&uiFam, 13.5f * scale, FontStyleBold, UnitPixel);
    Font subFont(&uiFam, 10.5f * scale, FontStyleRegular, UnitPixel);
    SolidBrush primaryBr(toGdiColor(pal.textPrimary));
    SolidBrush secondaryBr(toGdiColor(pal.textSecondary));

    StringFormat sfLeft;
    sfLeft.SetAlignment(StringAlignmentNear);
    sfLeft.SetLineAlignment(StringAlignmentCenter);
    sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);
    sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);

    StringFormat sfRight;
    sfRight.SetAlignment(StringAlignmentFar);
    sfRight.SetLineAlignment(StringAlignmentCenter);
    sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

    RectF titleRc(pad, 2.0f, panelW * 0.55f, headerH - 2.0f);
    g.DrawString(title.c_str(), -1, &titleFont, titleRc, &sfLeft, &primaryBr);

    RectF hkRc(panelW * 0.35f, 2.0f, panelW * 0.65f - pad, headerH - 2.0f);
    g.DrawString(hotkeyHint.c_str(), -1, &subFont, hkRc, &sfRight, &secondaryBr);
}

void drawSuitIcon(Graphics& g, int suit, float cx, float cy, float r, Color color) {
    SolidBrush br(color);
    GraphicsPath p;

    if (suit == 1) {
        PointF pts[4] = {
            { cx, cy - r },
            { cx + r * 0.78f, cy },
            { cx, cy + r },
            { cx - r * 0.78f, cy }
        };
        p.AddPolygon(pts, 4);
        g.FillPath(&br, &p);
    } else if (suit == 2) {
        float w = r * 1.0f;
        float h = r * 0.95f;
        p.AddBezier(cx, cy + h,
                    cx - w * 1.25f, cy + h * 0.1f,
                    cx - w * 1.05f, cy - h * 1.15f,
                    cx, cy - h * 0.32f);
        p.AddBezier(cx, cy - h * 0.32f,
                    cx + w * 1.05f, cy - h * 1.15f,
                    cx + w * 1.25f, cy + h * 0.1f,
                    cx, cy + h);
        p.CloseFigure();
        g.FillPath(&br, &p);
    } else if (suit == 3) {
        float w = r * 1.0f;
        float h = r * 0.95f;
        p.AddBezier(cx, cy - h,
                    cx + w * 1.25f, cy - h * 0.05f,
                    cx + w * 1.05f, cy + h * 0.95f,
                    cx, cy + h * 0.32f);
        p.AddBezier(cx, cy + h * 0.32f,
                    cx - w * 1.05f, cy + h * 0.95f,
                    cx - w * 1.25f, cy - h * 0.05f,
                    cx, cy - h);
        p.CloseFigure();
        g.FillPath(&br, &p);

        PointF stem[3] = {
            { cx, cy + h * 0.2f },
            { cx + w * 0.38f, cy + h * 1.0f },
            { cx - w * 0.38f, cy + h * 1.0f }
        };
        g.FillPolygon(&br, stem, 3);
    } else if (suit == 0) {
        float cr = r * 0.44f;
        g.FillEllipse(&br, cx - cr, cy - r * 0.92f, cr * 2.0f, cr * 2.0f);
        g.FillEllipse(&br, cx - r * 0.88f, cy - cr * 0.45f, cr * 2.0f, cr * 2.0f);
        g.FillEllipse(&br, cx + r * 0.88f - cr * 2.0f, cy - cr * 0.45f, cr * 2.0f, cr * 2.0f);
        g.FillEllipse(&br, cx - cr * 0.45f, cy - cr * 0.45f, cr * 0.9f, cr * 0.9f);
        PointF stem[3] = {
            { cx, cy + r * 0.1f },
            { cx + r * 0.38f, cy + r * 0.98f },
            { cx - r * 0.38f, cy + r * 0.98f }
        };
        g.FillPolygon(&br, stem, 3);
    }
}

void drawPlayingCard(
    Graphics& g,
    const PlayingCard& card,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    bool isPeekCard)
{
    SolidBrush shadowBr(toGdiColor(pal.cardShadow));
    g.FillRectangle(&shadowBr, x + 1.5f * scale, y + 2.0f * scale, w, h);

    SolidBrush cardBr(toGdiColor(isPeekCard ? pal.cardPeekBg : pal.cardBg));
    g.FillRectangle(&cardBr, x, y, w, h);

    Pen borderPen(toGdiColor(isPeekCard ? pal.cardPeekBorder : pal.cardBorder), std::max(1.0f, 1.3f * scale));
    g.DrawRectangle(&borderPen, x, y, w, h);

    if (!card.isValid()) return;

    Color fg = toGdiColor(card.isRed() ? pal.cardRed : pal.cardBlack);

    FontFamily fontFam(L"Segoe UI");
    float fontSize = (card.rank == 8 ? 11.0f : 12.5f) * scale;
    Font rankFont(&fontFam, fontSize, FontStyleBold, UnitPixel);
    SolidBrush textBr(fg);

    RectF rankRect(x + 2.5f * scale, y + 1.5f * scale, w - 5.0f * scale, h * 0.48f);
    StringFormat sfLeft;
    sfLeft.SetAlignment(StringAlignmentNear);
    sfLeft.SetLineAlignment(StringAlignmentNear);
    g.DrawString(card.rankStr(), -1, &rankFont, rankRect, &sfLeft, &textBr);

    drawSuitIcon(g, card.suit, x + w - 8.5f * scale, y + 9.0f * scale, 4.2f * scale, fg);
    drawSuitIcon(g, card.suit, x + w * 0.50f, y + h * 0.66f, 8.2f * scale, fg);
}

void drawDieFace(
    Graphics& g,
    int pips,
    const ThemePalette& pal,
    float x,
    float y,
    float size,
    float scale,
    bool highlight)
{
    SolidBrush shadowBr(toGdiColor(pal.cardShadow));
    g.FillRectangle(&shadowBr, x + 1.5f * scale, y + 2.0f * scale, size, size);

    SolidBrush bgBr(toGdiColor(highlight ? pal.cardPeekBg : pal.cardBg));
    g.FillRectangle(&bgBr, x, y, size, size);

    Pen borderPen(toGdiColor(highlight ? pal.cardPeekBorder : pal.cardBorder), std::max(1.0f, 1.3f * scale));
    g.DrawRectangle(&borderPen, x, y, size, size);

    if (pips < 1 || pips > 6) return;

    SolidBrush pipBr(toGdiColor(pips == 1 ? pal.cardRed : pal.cardBlack));
    float pr = std::max(1.8f, size * 0.105f);
    float left = x + size * 0.25f;
    float midX = x + size * 0.50f;
    float right = x + size * 0.75f;
    float top = y + size * 0.25f;
    float midY = y + size * 0.50f;
    float bot = y + size * 0.75f;

    auto pip = [&](float px, float py) {
        g.FillEllipse(&pipBr, px - pr, py - pr, pr * 2.0f, pr * 2.0f);
    };

    if (pips == 1 || pips == 3 || pips == 5) pip(midX, midY);
    if (pips >= 2) { pip(left, top); pip(right, bot); }
    if (pips >= 4) { pip(right, top); pip(left, bot); }
    if (pips == 6) { pip(left, midY); pip(right, midY); }
}

void drawCheckboxRow(
    Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    bool checked,
    const std::wstring& label,
    const std::wstring& shortcutBadge)
{
    SolidBrush rowBr(toGdiColor(checked ? pal.rowTurnBg : pal.rowBg));
    g.FillRectangle(&rowBr, x, y, w, h);
    Pen rowPen(toGdiColor(checked ? pal.rowTurnBorder : pal.rowBorder), 1.0f);
    g.DrawRectangle(&rowPen, x, y, w, h);

    float cbSize = std::min(15.0f * scale, h - 8.0f * scale);
    float cbX = x + 8.0f * scale;
    float cbY = y + (h - cbSize) * 0.5f;

    SolidBrush cbBg(toGdiColor(checked ? pal.badgeWinBg : pal.cardEmptyBg));
    g.FillRectangle(&cbBg, cbX, cbY, cbSize, cbSize);
    Pen cbPen(toGdiColor(checked ? pal.badgeWinText : pal.cardEmptyBorder), std::max(1.0f, 1.2f * scale));
    g.DrawRectangle(&cbPen, cbX, cbY, cbSize, cbSize);

    if (checked) {
        Pen tickPen(toGdiColor(pal.badgeWinText), std::max(1.8f, 2.0f * scale));
        g.DrawLine(&tickPen, cbX + cbSize * 0.20f, cbY + cbSize * 0.52f, cbX + cbSize * 0.44f, cbY + cbSize * 0.76f);
        g.DrawLine(&tickPen, cbX + cbSize * 0.44f, cbY + cbSize * 0.76f, cbX + cbSize * 0.82f, cbY + cbSize * 0.26f);
    }

    FontFamily uiFam(L"Segoe UI");
    Font lblFont(&uiFam, 11.2f * scale, FontStyleBold, UnitPixel);
    Font badgeFont(&uiFam, 10.0f * scale, FontStyleBold, UnitPixel);
    SolidBrush lblBr(toGdiColor(checked ? pal.textPrimary : pal.textSecondary));
    SolidBrush badgeBr(toGdiColor(checked ? pal.badgeWinText : pal.textAccent));

    StringFormat sfLeft;
    sfLeft.SetAlignment(StringAlignmentNear);
    sfLeft.SetLineAlignment(StringAlignmentCenter);
    sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);
    sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);

    StringFormat sfRight;
    sfRight.SetAlignment(StringAlignmentFar);
    sfRight.SetLineAlignment(StringAlignmentCenter);
    sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

    float textX = cbX + cbSize + 8.0f * scale;
    RectF lblRc(textX, y, w - (textX - x) - 52.0f * scale, h);
    g.DrawString(label.c_str(), -1, &lblFont, lblRc, &sfLeft, &lblBr);

    if (!shortcutBadge.empty()) {
        RectF bRc(x + w - 52.0f * scale, y, 44.0f * scale, h);
        g.DrawString(shortcutBadge.c_str(), -1, &badgeFont, bRc, &sfRight, &badgeBr);
    }
}

void drawKeyBadge(
    Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float size,
    float scale,
    const std::wstring& keyText,
    Color fillColor,
    Color borderColor,
    bool isCurrent)
{
    SolidBrush shadowBr(toGdiColor(pal.cardShadow));
    g.FillRectangle(&shadowBr, x + 1.5f * scale, y + 2.0f * scale, size, size);

    SolidBrush bgBr(fillColor);
    g.FillRectangle(&bgBr, x, y, size, size);

    Pen bPen(borderColor, isCurrent ? std::max(2.0f, 2.4f * scale) : std::max(1.0f, 1.3f * scale));
    g.DrawRectangle(&bPen, x, y, size, size);

    FontFamily uiFam(L"Segoe UI");
    float fontSize = (keyText.size() > 2 ? 10.0f : (isCurrent ? 18.0f : 13.5f)) * scale;
    Font keyFont(&uiFam, fontSize, FontStyleBold, UnitPixel);
    SolidBrush txtBr(Color(255, 250, 250, 252));

    StringFormat sfCenter;
    sfCenter.SetAlignment(StringAlignmentCenter);
    sfCenter.SetLineAlignment(StringAlignmentCenter);
    sfCenter.SetFormatFlags(StringFormatFlagsNoWrap);

    RectF rc(x, y, size, size);
    g.DrawString(keyText.c_str(), -1, &keyFont, rc, &sfCenter, &txtBr);
}

void drawTargetMeter(
    Graphics& g,
    const ThemePalette& pal,
    float x,
    float y,
    float w,
    float h,
    float scale,
    float valueNorm,
    float zoneMinNorm,
    float zoneMaxNorm,
    bool inZone)
{
    float v = std::clamp(valueNorm, 0.0f, 1.0f);
    float z0 = std::clamp(zoneMinNorm, 0.0f, 1.0f);
    float z1 = std::clamp(zoneMaxNorm, z0, 1.0f);

    SolidBrush trackBr(toGdiColor(pal.cardEmptyBg));
    g.FillRectangle(&trackBr, x, y, w, h);

    if (z1 > z0) {
        float zx = x + z0 * w;
        float zw = std::max(3.0f * scale, (z1 - z0) * w);
        SolidBrush zoneBr(toGdiColor(inZone ? pal.footerWinBg : pal.badgeWinBg));
        g.FillRectangle(&zoneBr, zx, y + 1.0f, zw, h - 2.0f);

        Pen zonePen(toGdiColor(pal.badgeWinText), std::max(1.0f, 1.2f * scale));
        g.DrawRectangle(&zonePen, zx, y + 1.0f, zw, h - 2.0f);
    }

    float centerX = x + ((z0 + z1) * 0.5f) * w;
    Pen centerPen(toGdiColor(pal.textPrimary), std::max(1.0f, 1.2f * scale));
    g.DrawLine(&centerPen, centerX, y, centerX, y + h);

    Pen outerPen(toGdiColor(inZone ? pal.footerWinBorder : pal.rowBorder), std::max(1.0f, 1.3f * scale));
    g.DrawRectangle(&outerPen, x, y, w, h);

    float markerW = std::max(4.0f, 5.0f * scale);
    float mx = x + v * w - markerW * 0.5f;
    SolidBrush mkBr(toGdiColor(inZone ? pal.badgeWinText : pal.textAccent));
    g.FillRectangle(&mkBr, mx, y - 2.0f * scale, markerW, h + 4.0f * scale);
}

}
