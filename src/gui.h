#ifndef GUI_H
#define GUI_H

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <vector>
#include <string>
#include <functional>

// Forward declarations
struct Module;
struct Setting;

// Setting types
enum SettingType
{
    SETTING_BOOL,
    SETTING_SLIDER_INT,
    SETTING_SLIDER_FLOAT,
    SETTING_COLOR,
};

struct Color4
{
    float r, g, b, a;
};

struct Setting
{
    std::string name;
    SettingType type;

    // Bool
    bool boolVal;

    // Slider
    float floatVal;
    float floatMin, floatMax;
    int intVal;
    int intMin, intMax;

    // Color
    Color4 colorVal;

    // Is this setting a child of another bool? (indented, only shown when parent is on)
    int parentIndex; // -1 = no parent

    Setting() : type(SETTING_BOOL), boolVal(false), floatVal(0), floatMin(0), floatMax(1),
                intVal(0), intMin(0), intMax(100), colorVal({1, 0, 0, 1}), parentIndex(-1) {}
};

struct Module
{
    std::string name;
    std::string description;
    bool enabled;
    std::vector<Setting> settings;
    std::string category;

    Module() : enabled(false) {}
};

struct Category
{
    std::string name;
    bool selected;
};

// GUI state
struct GuiState
{
    bool open;
    float windowX, windowY;
    float windowW, windowH;
    bool dragging;
    float dragOffsetX, dragOffsetY;

    int selectedCategory;
    float scrollOffset;
    float maxScroll;

    // Mouse state
    int mouseX, mouseY;
    bool mouseDown;
    bool mouseClicked; // true for one frame on click
    bool mouseReleased;

    // Slider dragging
    int draggingSlider;       // index into current module's settings, or -1
    int draggingSliderModule; // which module

    GuiState() : open(false), windowX(200), windowY(100), windowW(520), windowH(400),
                 dragging(false), dragOffsetX(0), dragOffsetY(0),
                 selectedCategory(0), scrollOffset(0), maxScroll(0),
                 mouseX(0), mouseY(0), mouseDown(false), mouseClicked(false),
                 mouseReleased(false), draggingSlider(-1), draggingSliderModule(-1) {}
};

// Global GUI data
extern std::vector<Module> g_modules;
extern std::vector<Category> g_categories;
extern GuiState g_gui;

// Functions
void Gui_Init();
void Gui_Render(ID2D1HwndRenderTarget *rt, IDWriteFactory *dwFactory);
void Gui_HandleMouse(int x, int y, bool down);
bool Gui_IsOpen();
void Gui_Toggle();
void Gui_ResetInputState();

// Module getters (for use by features)
Module *FindModule(const std::string &name);
bool GetModuleBool(const std::string &module, const std::string &setting);
int GetModuleInt(const std::string &module, const std::string &setting);
float GetModuleFloat(const std::string &module, const std::string &setting);
Color4 GetModuleColor(const std::string &module, const std::string &setting);

#endif