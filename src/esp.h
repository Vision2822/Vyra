#ifndef ESP_H
#define ESP_H

#include <d2d1.h>
#include <dwrite.h>
#include <vector>
#include <string>

struct EntityData
{
    double x, y, z;
    double eyeHeight;
    float health;
    float maxHealth;
    std::string name;
    std::string type; // "player", "hostile", "passive"
    double distance;
    bool isPlayer;

    float screenX, screenY;
    float screenTopX, screenTopY;
    bool onScreen;
};

struct ESPData
{
    std::vector<EntityData> entities;
    float fov;
    int screenWidth, screenHeight;
    double cameraX, cameraY, cameraZ;
    float cameraPitch, cameraYaw;
    bool valid;
    int frameCounter;
};

extern ESPData g_espData;

bool ESP_ReadEntities();
void ESP_ProjectEntities();
void ESP_Render(ID2D1HwndRenderTarget *rt, IDWriteFactory *dwFactory);

#endif