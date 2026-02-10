#include "gui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

std::vector<Module>
    g_modules;
std::vector<Category> g_categories;
GuiState g_gui;

// Color constants
static const D2D1_COLOR_F COL_BG = {0.08f, 0.08f, 0.12f, 0.95f};
static const D2D1_COLOR_F COL_SIDEBAR = {0.06f, 0.06f, 0.09f, 0.98f};
static const D2D1_COLOR_F COL_TITLE_BAR = {0.05f, 0.05f, 0.08f, 0.98f};
static const D2D1_COLOR_F COL_ACCENT = {0.25f, 0.55f, 1.0f, 1.0f};
static const D2D1_COLOR_F COL_ACCENT_DIM = {0.20f, 0.45f, 0.85f, 0.7f};
static const D2D1_COLOR_F COL_TEXT = {0.95f, 0.95f, 0.97f, 1.0f};
static const D2D1_COLOR_F COL_TEXT_DIM = {0.55f, 0.55f, 0.60f, 1.0f};
static const D2D1_COLOR_F COL_TOGGLE_ON = {0.25f, 0.55f, 1.0f, 1.0f};
static const D2D1_COLOR_F COL_TOGGLE_OFF = {0.25f, 0.25f, 0.30f, 1.0f};
static const D2D1_COLOR_F COL_SLIDER_BG = {0.15f, 0.15f, 0.20f, 1.0f};
static const D2D1_COLOR_F COL_HOVER = {0.12f, 0.12f, 0.18f, 1.0f};
static const D2D1_COLOR_F COL_SEPARATOR = {0.15f, 0.15f, 0.22f, 0.8f};

// Cached DWrite formats
static IDWriteTextFormat *g_fntTitle = nullptr;
static IDWriteTextFormat *g_fntCategory = nullptr;
static IDWriteTextFormat *g_fntModule = nullptr;
static IDWriteTextFormat *g_fntSetting = nullptr;
static IDWriteTextFormat *g_fntSmall = nullptr;

static bool g_fontsCreated = false;

static void CreateFonts(IDWriteFactory *dw)
{
    if (g_fontsCreated)
        return;
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"en-us", &g_fntTitle);
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"en-us", &g_fntCategory);
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.5f, L"en-us", &g_fntModule);
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &g_fntSetting);
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.0f, L"en-us", &g_fntSmall);
    g_fontsCreated = true;
}

static bool PointInRect(float px, float py, float x, float y, float w, float h)
{
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

void Gui_Init()
{
    // Categories
    g_categories.push_back({"Render", true});
    g_categories.push_back({"Combat", false});
    g_categories.push_back({"Movement", false});
    g_categories.push_back({"Player", false});

    // === COORDINATES MODULE ===
    {
        Module m;
        m.name = "Coordinates";
        m.description = "Show your XYZ position";
        m.enabled = true; // on by default
        m.category = "Render";
        g_modules.push_back(m);
    }

    // === BOX ESP MODULE ===
    {
        Module m;
        m.name = "Box ESP";
        m.description = "Draw boxes around entities";
        m.enabled = false;
        m.category = "Render";

        Setting s;

        // Players checkbox
        s = Setting();
        s.name = "Players";
        s.type = SETTING_BOOL;
        s.boolVal = true;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Hostile Mobs
        s = Setting();
        s.name = "Hostile Mobs";
        s.type = SETTING_BOOL;
        s.boolVal = true;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Passive Mobs
        s = Setting();
        s.name = "Passive Mobs";
        s.type = SETTING_BOOL;
        s.boolVal = false;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Range slider
        s = Setting();
        s.name = "Range";
        s.type = SETTING_SLIDER_INT;
        s.intVal = 64;
        s.intMin = 8;
        s.intMax = 256;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Show Name
        s = Setting();
        s.name = "Show Name";
        s.type = SETTING_BOOL;
        s.boolVal = true;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Show Distance
        s = Setting();
        s.name = "Show Distance";
        s.type = SETTING_BOOL;
        s.boolVal = true;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Show Health
        s = Setting();
        s.name = "Show Health";
        s.type = SETTING_BOOL;
        s.boolVal = true;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Update Rate
        s = Setting();
        s.name = "Update Frames";
        s.type = SETTING_SLIDER_INT;
        s.intVal = 3;
        s.intMin = 1;
        s.intMax = 10;
        s.parentIndex = -1;
        m.settings.push_back(s);

        // Box Color
        s = Setting();
        s.name = "Box Color";
        s.type = SETTING_COLOR;
        s.colorVal = {1.0f, 0.2f, 0.2f, 1.0f};
        s.parentIndex = -1;
        m.settings.push_back(s);

        g_modules.push_back(m);
    }

    // Placeholder modules for other categories
    {
        Module m;
        m.name = "Kill Aura";
        m.description = "Coming soon";
        m.enabled = false;
        m.category = "Combat";
        g_modules.push_back(m);
    }
    {
        Module m;
        m.name = "Speed";
        m.description = "Coming soon";
        m.enabled = false;
        m.category = "Movement";
        g_modules.push_back(m);
    }
    {
        Module m;
        m.name = "No Fall";
        m.description = "Coming soon";
        m.enabled = false;
        m.category = "Player";
        g_modules.push_back(m);
    }
}

void Gui_Toggle()
{
    g_gui.open = !g_gui.open;
}

void Gui_ResetInputState()
{
    g_gui.mouseClicked = false;
    g_gui.mouseReleased = false;
}

bool Gui_IsOpen()
{
    return g_gui.open;
}

void Gui_HandleMouse(int x, int y, bool down)
{
    bool wasDown = g_gui.mouseDown;
    g_gui.mouseX = x;
    g_gui.mouseY = y;
    g_gui.mouseDown = down;
    g_gui.mouseClicked = (down && !wasDown);
    g_gui.mouseReleased = (!down && wasDown);
}

// Helper to draw rounded rect
static void DrawRoundedRect(ID2D1HwndRenderTarget *rt, float x, float y, float w, float h,
                            float r, ID2D1Brush *brush)
{
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r), brush);
}

// Helper to draw text
static void DrawText(ID2D1HwndRenderTarget *rt, const wchar_t *text, IDWriteTextFormat *fmt,
                     float x, float y, float w, float h, ID2D1Brush *brush)
{
    rt->DrawText(text, (UINT32)wcslen(text), fmt, D2D1::RectF(x, y, x + w, y + h), brush);
}

// Render a toggle switch
static bool RenderToggle(ID2D1HwndRenderTarget *rt, float x, float y, bool value,
                         GuiState &gui, ID2D1SolidColorBrush *onBrush, ID2D1SolidColorBrush *offBrush,
                         ID2D1SolidColorBrush *knobBrush)
{
    float w = 32.0f, h = 16.0f;
    bool clicked = false;

    if (gui.mouseClicked && PointInRect((float)gui.mouseX, (float)gui.mouseY, x, y, w, h))
    {
        clicked = true;
    }

    // Track background
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), h / 2, h / 2),
        value ? onBrush : offBrush);

    // Knob
    float knobX = value ? (x + w - h + 2) : (x + 2);
    D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(knobX + (h - 4) / 2, y + h / 2), (h - 4) / 2, (h - 4) / 2);
    rt->FillEllipse(knob, knobBrush);

    return clicked;
}

// Render a slider
static bool RenderSlider(ID2D1HwndRenderTarget *rt, float x, float y, float w,
                         float value, float minVal, float maxVal, GuiState &gui, int sliderID, int moduleID,
                         ID2D1SolidColorBrush *fillBrush, ID2D1SolidColorBrush *bgBrush,
                         ID2D1SolidColorBrush *knobBrush, float *outValue)
{

    float h = 8.0f;
    float sliderY = y + 4;
    float fraction = (value - minVal) / (maxVal - minVal);
    float fillW = fraction * w;

    // Background track
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(x, sliderY, x + w, sliderY + h), 4, 4), bgBrush);

    // Filled portion
    if (fillW > 0)
    {
        rt->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x, sliderY, x + fillW, sliderY + h), 4, 4), fillBrush);
    }

    // Knob
    float knobX = x + fillW;
    D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(knobX, sliderY + h / 2), 6, 6);
    rt->FillEllipse(knob, knobBrush);

    // Handle dragging
    bool changed = false;
    float hitY = sliderY - 6;
    float hitH = h + 12;

    if (gui.mouseClicked && PointInRect((float)gui.mouseX, (float)gui.mouseY, x - 6, hitY, w + 12, hitH))
    {
        gui.draggingSlider = sliderID;
        gui.draggingSliderModule = moduleID;
    }

    if (gui.draggingSlider == sliderID && gui.draggingSliderModule == moduleID && gui.mouseDown)
    {
        float newFrac = ((float)gui.mouseX - x) / w;
        if (newFrac < 0)
            newFrac = 0;
        if (newFrac > 1)
            newFrac = 1;
        *outValue = minVal + newFrac * (maxVal - minVal);
        changed = true;
    }

    if (gui.mouseReleased && gui.draggingSlider == sliderID && gui.draggingSliderModule == moduleID)
    {
        gui.draggingSlider = -1;
        gui.draggingSliderModule = -1;
    }

    return changed;
}

// Color preset buttons
static const Color4 COLOR_PRESETS[] = {
    {1.0f, 0.2f, 0.2f, 1.0f}, // Red
    {1.0f, 0.5f, 0.1f, 1.0f}, // Orange
    {1.0f, 1.0f, 0.2f, 1.0f}, // Yellow
    {0.2f, 1.0f, 0.2f, 1.0f}, // Green
    {0.2f, 0.8f, 1.0f, 1.0f}, // Cyan
    {0.3f, 0.5f, 1.0f, 1.0f}, // Blue
    {0.7f, 0.3f, 1.0f, 1.0f}, // Purple
    {1.0f, 0.3f, 0.7f, 1.0f}, // Pink
    {1.0f, 1.0f, 1.0f, 1.0f}, // White
};
static const int NUM_COLOR_PRESETS = 9;

void Gui_Render(ID2D1HwndRenderTarget *rt, IDWriteFactory *dwFactory)
{
    if (!g_gui.open)
        return;

    CreateFonts(dwFactory);

    // Create brushes (we create them each frame for simplicity — minimal cost)
    ID2D1SolidColorBrush *bBG = nullptr;
    ID2D1SolidColorBrush *bSidebar = nullptr;
    ID2D1SolidColorBrush *bTitleBar = nullptr;
    ID2D1SolidColorBrush *bAccent = nullptr;
    ID2D1SolidColorBrush *bAccentDim = nullptr;
    ID2D1SolidColorBrush *bText = nullptr;
    ID2D1SolidColorBrush *bTextDim = nullptr;
    ID2D1SolidColorBrush *bToggleOn = nullptr;
    ID2D1SolidColorBrush *bToggleOff = nullptr;
    ID2D1SolidColorBrush *bSliderBG = nullptr;
    ID2D1SolidColorBrush *bHover = nullptr;
    ID2D1SolidColorBrush *bSeparator = nullptr;
    ID2D1SolidColorBrush *bWhite = nullptr;

    rt->CreateSolidColorBrush(COL_BG, &bBG);
    rt->CreateSolidColorBrush(COL_SIDEBAR, &bSidebar);
    rt->CreateSolidColorBrush(COL_TITLE_BAR, &bTitleBar);
    rt->CreateSolidColorBrush(COL_ACCENT, &bAccent);
    rt->CreateSolidColorBrush(COL_ACCENT_DIM, &bAccentDim);
    rt->CreateSolidColorBrush(COL_TEXT, &bText);
    rt->CreateSolidColorBrush(COL_TEXT_DIM, &bTextDim);
    rt->CreateSolidColorBrush(COL_TOGGLE_ON, &bToggleOn);
    rt->CreateSolidColorBrush(COL_TOGGLE_OFF, &bToggleOff);
    rt->CreateSolidColorBrush(COL_SLIDER_BG, &bSliderBG);
    rt->CreateSolidColorBrush(COL_HOVER, &bHover);
    rt->CreateSolidColorBrush(COL_SEPARATOR, &bSeparator);
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &bWhite);

    float wx = g_gui.windowX;
    float wy = g_gui.windowY;
    float ww = g_gui.windowW;
    float wh = g_gui.windowH;

    // Handle window dragging
    float titleBarH = 36.0f;
    if (g_gui.mouseClicked && PointInRect((float)g_gui.mouseX, (float)g_gui.mouseY,
                                          wx, wy, ww, titleBarH))
    {
        g_gui.dragging = true;
        g_gui.dragOffsetX = g_gui.mouseX - wx;
        g_gui.dragOffsetY = g_gui.mouseY - wy;
    }
    if (g_gui.dragging && g_gui.mouseDown)
    {
        g_gui.windowX = g_gui.mouseX - g_gui.dragOffsetX;
        g_gui.windowY = g_gui.mouseY - g_gui.dragOffsetY;
        wx = g_gui.windowX;
        wy = g_gui.windowY;
    }
    if (g_gui.mouseReleased)
    {
        g_gui.dragging = false;
    }

    float sidebarW = 120.0f;

    // Main background
    DrawRoundedRect(rt, wx, wy, ww, wh, 8, bBG);

    // Title bar
    DrawRoundedRect(rt, wx, wy, ww, titleBarH, 8, bTitleBar);
    // Fix bottom corners of title bar (overlap with main body)
    rt->FillRectangle(D2D1::RectF(wx, wy + titleBarH - 8, wx + ww, wy + titleBarH), bTitleBar);

    // Title text
    DrawText(rt, L"Vyra", g_fntTitle, wx + 14, wy + 8, 100, 24, bAccent);

    // Version
    DrawText(rt, L"v1.0", g_fntSmall, wx + 58, wy + 12, 50, 16, bTextDim);

    // Close hint
    DrawText(rt, L"[`] close", g_fntSmall, wx + ww - 70, wy + 12, 65, 16, bTextDim);

    // Sidebar background
    rt->FillRectangle(D2D1::RectF(wx, wy + titleBarH, wx + sidebarW, wy + wh - 8), bSidebar);
    // Fix bottom-left corner
    DrawRoundedRect(rt, wx, wy + wh - 16, 16, 16, 8, bSidebar);
    rt->FillRectangle(D2D1::RectF(wx + 8, wy + wh - 16, wx + sidebarW, wy + wh), bSidebar);

    // Separator line between sidebar and content
    rt->FillRectangle(D2D1::RectF(wx + sidebarW, wy + titleBarH, wx + sidebarW + 1, wy + wh), bSeparator);

    // Render categories in sidebar
    float catY = wy + titleBarH + 12;
    for (int i = 0; i < (int)g_categories.size(); i++)
    {
        float catH = 30.0f;
        bool hovered = PointInRect((float)g_gui.mouseX, (float)g_gui.mouseY,
                                   wx, catY, sidebarW, catH);

        if (g_gui.selectedCategory == i)
        {
            // Selected indicator
            rt->FillRectangle(D2D1::RectF(wx + 2, catY + 4, wx + 4.5f, catY + catH - 4), bAccent);
            DrawRoundedRect(rt, wx + 2, catY, sidebarW - 4, catH, 4, bHover);
        }
        else if (hovered)
        {
            DrawRoundedRect(rt, wx + 2, catY, sidebarW - 4, catH, 4, bHover);
        }

        if (g_gui.mouseClicked && hovered)
        {
            g_gui.selectedCategory = i;
            g_gui.scrollOffset = 0;
        }

        // Category icon placeholder (just first letter)
        wchar_t catName[64];
        mbstowcs(catName, g_categories[i].name.c_str(), 64);
        DrawText(rt, catName, g_fntCategory,
                 wx + 16, catY + 6, sidebarW - 20, catH,
                 g_gui.selectedCategory == i ? bText : bTextDim);

        catY += catH;
    }

    // === CONTENT AREA ===
    float contentX = wx + sidebarW + 1;
    float contentY = wy + titleBarH;
    float contentW = ww - sidebarW - 1;
    float contentH = wh - titleBarH;

    // Get current category name
    std::string currentCat = g_categories[g_gui.selectedCategory].name;

    // Render modules for this category
    float itemY = contentY + 10 - g_gui.scrollOffset;
    float totalContentH = 0;

    for (int mi = 0; mi < (int)g_modules.size(); mi++)
    {
        Module &mod = g_modules[mi];
        if (mod.category != currentCat)
            continue;

        float modStartY = itemY;

        // Module header
        float modH = 36.0f;
        bool modHovered = PointInRect((float)g_gui.mouseX, (float)g_gui.mouseY,
                                      contentX, itemY, contentW, modH) &&
                          PointInRect((float)g_gui.mouseX, (float)g_gui.mouseY, wx, wy, ww, wh);

        if (modHovered)
        {
            DrawRoundedRect(rt, contentX + 6, itemY, contentW - 12, modH, 4, bHover);
        }

        // Module name
        wchar_t modName[64];
        mbstowcs(modName, mod.name.c_str(), 64);
        DrawText(rt, modName, g_fntModule,
                 contentX + 16, itemY + 9, contentW - 80, modH, bText);

        // Description
        wchar_t modDesc[128];
        mbstowcs(modDesc, mod.description.c_str(), 128);
        DrawText(rt, modDesc, g_fntSmall,
                 contentX + 16, itemY + 22, contentW - 80, 14, bTextDim);

        // Toggle switch
        float toggleX = contentX + contentW - 52;
        float toggleY = itemY + 10;
        if (RenderToggle(rt, toggleX, toggleY, mod.enabled, g_gui, bToggleOn, bToggleOff, bWhite))
        {
            mod.enabled = !mod.enabled;
        }

        itemY += modH;

        // Settings (only show if module is enabled)
        if (mod.enabled && !mod.settings.empty())
        {
            // Separator
            rt->FillRectangle(D2D1::RectF(contentX + 20, itemY, contentX + contentW - 20, itemY + 1), bSeparator);
            itemY += 6;

            for (int si = 0; si < (int)mod.settings.size(); si++)
            {
                Setting &s = mod.settings[si];
                float settingH = 28.0f;
                float indent = 24.0f;

                // Check parent visibility
                if (s.parentIndex >= 0 && s.parentIndex < (int)mod.settings.size())
                {
                    if (!mod.settings[s.parentIndex].boolVal)
                        continue;
                    indent = 40.0f;
                }

                wchar_t sName[64];
                mbstowcs(sName, s.name.c_str(), 64);

                if (s.type == SETTING_BOOL)
                {
                    // Checkbox style toggle
                    DrawText(rt, sName, g_fntSetting,
                             contentX + indent, itemY + 5, contentW - indent - 60, settingH, bText);

                    float tX = contentX + contentW - 52;
                    float tY = itemY + 6;
                    if (RenderToggle(rt, tX, tY, s.boolVal, g_gui, bToggleOn, bToggleOff, bWhite))
                    {
                        s.boolVal = !s.boolVal;
                    }

                    itemY += settingH;
                }
                else if (s.type == SETTING_SLIDER_INT)
                {
                    DrawText(rt, sName, g_fntSetting,
                             contentX + indent, itemY + 2, contentW - indent - 60, 16, bText);

                    // Value text
                    wchar_t valText[32];
                    swprintf(valText, 32, L"%d", s.intVal);
                    DrawText(rt, valText, g_fntSetting,
                             contentX + contentW - 50, itemY + 2, 40, 16, bAccent);

                    itemY += 18;

                    // Slider bar
                    float sliderX = contentX + indent;
                    float sliderW = contentW - indent - 24;
                    float outVal = (float)s.intVal;
                    if (RenderSlider(rt, sliderX, itemY, sliderW,
                                     (float)s.intVal, (float)s.intMin, (float)s.intMax,
                                     g_gui, si, mi, bAccent, bSliderBG, bWhite, &outVal))
                    {
                        s.intVal = (int)(outVal + 0.5f);
                    }

                    itemY += 20;
                }
                else if (s.type == SETTING_SLIDER_FLOAT)
                {
                    DrawText(rt, sName, g_fntSetting,
                             contentX + indent, itemY + 2, contentW - indent - 60, 16, bText);

                    wchar_t valText[32];
                    swprintf(valText, 32, L"%.1f", s.floatVal);
                    DrawText(rt, valText, g_fntSetting,
                             contentX + contentW - 50, itemY + 2, 40, 16, bAccent);

                    itemY += 18;

                    float sliderX = contentX + indent;
                    float sliderW = contentW - indent - 24;
                    float outVal = s.floatVal;
                    if (RenderSlider(rt, sliderX, itemY, sliderW,
                                     s.floatVal, s.floatMin, s.floatMax,
                                     g_gui, si, mi, bAccent, bSliderBG, bWhite, &outVal))
                    {
                        s.floatVal = outVal;
                    }

                    itemY += 20;
                }
                else if (s.type == SETTING_COLOR)
                {
                    DrawText(rt, sName, g_fntSetting,
                             contentX + indent, itemY + 2, contentW - indent - 60, 16, bText);

                    // Current color preview
                    ID2D1SolidColorBrush *cBrush = nullptr;
                    rt->CreateSolidColorBrush(
                        D2D1::ColorF(s.colorVal.r, s.colorVal.g, s.colorVal.b, s.colorVal.a), &cBrush);
                    if (cBrush)
                    {
                        DrawRoundedRect(rt, contentX + contentW - 52, itemY + 4, 28, 14, 3, cBrush);
                        cBrush->Release();
                    }

                    itemY += 22;

                    // Color preset buttons
                    float presetX = contentX + indent;
                    float presetSize = 18.0f;
                    float presetGap = 4.0f;

                    for (int c = 0; c < NUM_COLOR_PRESETS; c++)
                    {
                        ID2D1SolidColorBrush *pBrush = nullptr;
                        rt->CreateSolidColorBrush(
                            D2D1::ColorF(COLOR_PRESETS[c].r, COLOR_PRESETS[c].g, COLOR_PRESETS[c].b, 1.0f),
                            &pBrush);
                        if (pBrush)
                        {
                            float px = presetX + c * (presetSize + presetGap);
                            DrawRoundedRect(rt, px, itemY, presetSize, presetSize, 3, pBrush);

                            // Selection border
                            if (fabsf(s.colorVal.r - COLOR_PRESETS[c].r) < 0.05f &&
                                fabsf(s.colorVal.g - COLOR_PRESETS[c].g) < 0.05f &&
                                fabsf(s.colorVal.b - COLOR_PRESETS[c].b) < 0.05f)
                            {
                                rt->DrawRoundedRectangle(
                                    D2D1::RoundedRect(D2D1::RectF(px - 1, itemY - 1, px + presetSize + 1, itemY + presetSize + 1), 4, 4),
                                    bWhite, 1.5f);
                            }

                            // Click to select
                            if (g_gui.mouseClicked && PointInRect((float)g_gui.mouseX, (float)g_gui.mouseY,
                                                                  px, itemY, presetSize, presetSize))
                            {
                                s.colorVal = COLOR_PRESETS[c];
                            }

                            pBrush->Release();
                        }
                    }

                    itemY += presetSize + 8;
                }
            }

            itemY += 4;
        }

        // Separator between modules
        rt->FillRectangle(D2D1::RectF(contentX + 12, itemY, contentX + contentW - 12, itemY + 1), bSeparator);
        itemY += 8;

        totalContentH = itemY - (contentY + 10 - g_gui.scrollOffset);
    }

    // Update scroll limits
    g_gui.maxScroll = totalContentH - contentH + 20;
    if (g_gui.maxScroll < 0)
        g_gui.maxScroll = 0;
    if (g_gui.scrollOffset > g_gui.maxScroll)
        g_gui.scrollOffset = g_gui.maxScroll;
    if (g_gui.scrollOffset < 0)
        g_gui.scrollOffset = 0;

    // Cleanup brushes
    if (bBG)
        bBG->Release();
    if (bSidebar)
        bSidebar->Release();
    if (bTitleBar)
        bTitleBar->Release();
    if (bAccent)
        bAccent->Release();
    if (bAccentDim)
        bAccentDim->Release();
    if (bText)
        bText->Release();
    if (bTextDim)
        bTextDim->Release();
    if (bToggleOn)
        bToggleOn->Release();
    if (bToggleOff)
        bToggleOff->Release();
    if (bSliderBG)
        bSliderBG->Release();
    if (bHover)
        bHover->Release();
    if (bSeparator)
        bSeparator->Release();
    if (bWhite)
        bWhite->Release();
}

Module *FindModule(const std::string &name)
{
    for (auto &m : g_modules)
    {
        if (m.name == name)
            return &m;
    }
    return nullptr;
}

bool GetModuleBool(const std::string &module, const std::string &setting)
{
    Module *m = FindModule(module);
    if (!m)
        return false;
    if (setting.empty())
        return m->enabled;
    for (auto &s : m->settings)
    {
        if (s.name == setting)
            return s.boolVal;
    }
    return false;
}

int GetModuleInt(const std::string &module, const std::string &setting)
{
    Module *m = FindModule(module);
    if (!m)
        return 0;
    for (auto &s : m->settings)
    {
        if (s.name == setting)
            return s.intVal;
    }
    return 0;
}

float GetModuleFloat(const std::string &module, const std::string &setting)
{
    Module *m = FindModule(module);
    if (!m)
        return 0;
    for (auto &s : m->settings)
    {
        if (s.name == setting)
            return s.floatVal;
    }
    return 0;
}

Color4 GetModuleColor(const std::string &module, const std::string &setting)
{
    Module *m = FindModule(module);
    if (!m)
        return {1, 1, 1, 1};
    for (auto &s : m->settings)
    {
        if (s.name == setting)
            return s.colorVal;
    }
    return {1, 1, 1, 1};
}