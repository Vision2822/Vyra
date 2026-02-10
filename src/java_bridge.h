#ifndef JAVA_BRIDGE_H
#define JAVA_BRIDGE_H

struct PlayerCoords
{
    double x;
    double y;
    double z;
    float pitch;
    float yaw;
    bool valid;
};

bool JavaBridge_Init();
void JavaBridge_Shutdown();
PlayerCoords JavaBridge_GetCoords();

#endif