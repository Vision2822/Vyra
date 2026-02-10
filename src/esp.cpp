#include "esp.h"
#include "gui.h"
#include "../include/jni.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>

// ============================================================================
//  GLOBALS
// ============================================================================

ESPData g_espData;

// ============================================================================
//  JNI STATE (all static, internal to this file)
// ============================================================================

typedef jint(JNICALL *JNI_GetCreatedJavaVMs_t)(JavaVM **, jsize, jsize *);

static JavaVM *s_jvm = nullptr;
static JNIEnv *s_env = nullptr;
static bool s_attached = false;
static bool s_cacheBuilt = false;

static jobject s_classLoader = nullptr;
static jmethodID s_loadClassMid = nullptr;

// Minecraft
static jclass s_mcClass = nullptr;
static jfieldID s_mcInstanceField = nullptr;
static jfieldID s_mcPlayerField = nullptr;
static jfieldID s_mcWorldField = nullptr;

// Entity iteration
static jmethodID s_getEntitiesMid = nullptr;
static jmethodID s_iteratorMid = nullptr;
static jmethodID s_hasNextMid = nullptr;
static jmethodID s_nextMid = nullptr;

// Entity position
static jmethodID s_getXMid = nullptr;
static jmethodID s_getYMid = nullptr;
static jmethodID s_getZMid = nullptr;

// Pitch/Yaw — direct field or reflection
static jfieldID s_pitchField = nullptr;
static jfieldID s_yawField = nullptr;
static jobject s_yawReflField = nullptr;
static jmethodID s_reflGetFloatMid = nullptr;
static bool s_useReflYaw = false;

// Entity info
static jmethodID s_getEyeHeightMid = nullptr;
static jmethodID s_getHealthMid = nullptr;
static jmethodID s_getMaxHealthMid = nullptr;
static jmethodID s_getNameMid = nullptr;
static jmethodID s_getStringMid = nullptr;

// Type checking
static jclass s_entityClass = nullptr;
static jclass s_livingEntityClass = nullptr;
static jclass s_playerEntityClass = nullptr;
static jclass s_monsterClass = nullptr;
static jclass s_animalClass = nullptr;

// Rendering
static IDWriteTextFormat *s_espFont = nullptr;
static bool s_espFontCreated = false;

// Logging
static FILE *s_log = nullptr;

// ============================================================================
//  LOGGING
// ============================================================================

static void EspLog(const char *fmt, ...)
{
    if (!s_log)
        s_log = fopen("D:\\Vyra\\Vyra\\esp_log.txt", "w");
    if (s_log)
    {
        va_list args;
        va_start(args, fmt);
        vfprintf(s_log, fmt, args);
        va_end(args);
        fprintf(s_log, "\n");
        fflush(s_log);
    }
}

// ============================================================================
//  JNI HELPERS
// ============================================================================

static jobject GetRenderThreadClassLoader(JNIEnv *env)
{
    jclass threadClass = env->FindClass("java/lang/Thread");
    if (!threadClass)
        return nullptr;

    jmethodID getAllTraces = env->GetStaticMethodID(threadClass, "getAllStackTraces", "()Ljava/util/Map;");
    jobject map = env->CallStaticObjectMethod(threadClass, getAllTraces);
    jclass mapClass = env->FindClass("java/util/Map");
    jmethodID keySet = env->GetMethodID(mapClass, "keySet", "()Ljava/util/Set;");
    jobject keys = env->CallObjectMethod(map, keySet);
    jclass setClass = env->FindClass("java/util/Set");
    jmethodID toArray = env->GetMethodID(setClass, "toArray", "()[Ljava/lang/Object;");
    jobjectArray threads = (jobjectArray)env->CallObjectMethod(keys, toArray);
    jsize count = env->GetArrayLength(threads);

    jmethodID getName = env->GetMethodID(threadClass, "getName", "()Ljava/lang/String;");
    jmethodID getCL = env->GetMethodID(threadClass, "getContextClassLoader", "()Ljava/lang/ClassLoader;");

    for (int i = 0; i < count; i++)
    {
        jobject t = env->GetObjectArrayElement(threads, i);
        if (!t)
            continue;
        jstring name = (jstring)env->CallObjectMethod(t, getName);
        const char *nameStr = name ? env->GetStringUTFChars(name, nullptr) : "";
        if (strcmp(nameStr, "Render thread") == 0)
        {
            jobject cl = env->CallObjectMethod(t, getCL);
            if (name)
                env->ReleaseStringUTFChars(name, nameStr);
            if (cl)
                return env->NewGlobalRef(cl);
        }
        if (name)
            env->ReleaseStringUTFChars(name, nameStr);
        env->DeleteLocalRef(t);
    }
    return nullptr;
}

static jclass LoadClass(JNIEnv *env, const char *dotName)
{
    if (!s_classLoader || !s_loadClassMid)
        return nullptr;
    jstring nameStr = env->NewStringUTF(dotName);
    if (!nameStr)
        return nullptr;
    jobject result = env->CallObjectMethod(s_classLoader, s_loadClassMid, nameStr);
    env->DeleteLocalRef(nameStr);
    if (env->ExceptionCheck())
    {
        env->ExceptionClear();
        return nullptr;
    }
    return (jclass)result;
}

// ============================================================================
//  YAW REFLECTION FALLBACK
// ============================================================================

static void SetupYawReflection(JNIEnv *env, jobject player)
{
    jclass playerClass = env->GetObjectClass(player);
    jclass classClass = env->FindClass("java/lang/Class");
    jmethodID getSuperclass = env->GetMethodID(classClass, "getSuperclass", "()Ljava/lang/Class;");
    jmethodID getDeclaredField = env->GetMethodID(classClass, "getDeclaredField",
                                                  "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
    jclass fieldClass = env->FindClass("java/lang/reflect/Field");
    jmethodID setAccessible = env->GetMethodID(fieldClass, "setAccessible", "(Z)V");
    jmethodID getFloat = env->GetMethodID(fieldClass, "getFloat", "(Ljava/lang/Object;)F");

    const char *candidates[] = {"field_5982", "field_6031", "field_5965", nullptr};

    for (int n = 0; candidates[n] && !s_yawReflField; n++)
    {
        jstring fieldName = env->NewStringUTF(candidates[n]);
        jclass searchClass = (jclass)env->NewLocalRef(playerClass);

        for (int depth = 0; depth < 15 && searchClass; depth++)
        {
            jobject fieldObj = env->CallObjectMethod(searchClass, getDeclaredField, fieldName);
            if (env->ExceptionCheck())
            {
                env->ExceptionClear();
                jclass parent = (jclass)env->CallObjectMethod(searchClass, getSuperclass);
                env->DeleteLocalRef(searchClass);
                searchClass = parent;
                continue;
            }
            if (fieldObj)
            {
                env->CallVoidMethod(fieldObj, setAccessible, JNI_TRUE);
                if (env->ExceptionCheck())
                    env->ExceptionClear();

                float testVal = env->CallFloatMethod(fieldObj, getFloat, player);
                if (!env->ExceptionCheck())
                {
                    EspLog("Yaw reflection OK: %s = %.2f (depth %d)", candidates[n], testVal, depth);
                    s_yawReflField = env->NewGlobalRef(fieldObj);
                    s_reflGetFloatMid = getFloat;
                    s_useReflYaw = true;
                }
                else
                {
                    env->ExceptionClear();
                }
                env->DeleteLocalRef(fieldObj);
                break;
            }
            jclass parent = (jclass)env->CallObjectMethod(searchClass, getSuperclass);
            env->DeleteLocalRef(searchClass);
            searchClass = parent;
        }
        env->DeleteLocalRef(fieldName);
        if (searchClass)
            env->DeleteLocalRef(searchClass);
    }

    if (!s_useReflYaw)
        EspLog("WARNING: Yaw not found via reflection!");
}

// ============================================================================
//  PROBE ROTATION FIELDS (diagnostic)
// ============================================================================

static void ProbeRotationFields(JNIEnv *env, jobject player)
{
    jclass playerClass = env->GetObjectClass(player);
    jclass classClass = env->FindClass("java/lang/Class");
    jmethodID getSuperclass = env->GetMethodID(classClass, "getSuperclass", "()Ljava/lang/Class;");
    jmethodID getDeclaredField = env->GetMethodID(classClass, "getDeclaredField",
                                                  "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
    jclass fieldClass = env->FindClass("java/lang/reflect/Field");
    jmethodID setAccessible = env->GetMethodID(fieldClass, "setAccessible", "(Z)V");
    jmethodID getFloat = env->GetMethodID(fieldClass, "getFloat", "(Ljava/lang/Object;)F");

    const char *fields[] = {"field_6031", "field_5965", "field_5982", "field_6004", nullptr};

    EspLog("=== Probing rotation float fields ===");
    for (int n = 0; fields[n]; n++)
    {
        jstring fieldName = env->NewStringUTF(fields[n]);
        jclass searchClass = (jclass)env->NewLocalRef(playerClass);

        for (int depth = 0; depth < 15 && searchClass; depth++)
        {
            jobject fieldObj = env->CallObjectMethod(searchClass, getDeclaredField, fieldName);
            if (env->ExceptionCheck())
            {
                env->ExceptionClear();
                jclass parent = (jclass)env->CallObjectMethod(searchClass, getSuperclass);
                env->DeleteLocalRef(searchClass);
                searchClass = parent;
                continue;
            }
            if (fieldObj)
            {
                env->CallVoidMethod(fieldObj, setAccessible, JNI_TRUE);
                if (env->ExceptionCheck())
                    env->ExceptionClear();
                float val = env->CallFloatMethod(fieldObj, getFloat, player);
                if (!env->ExceptionCheck())
                    EspLog("  %s = %.4f (depth %d)", fields[n], val, depth);
                else
                {
                    env->ExceptionClear();
                    EspLog("  %s = READ_ERROR (depth %d)", fields[n], depth);
                }
                env->DeleteLocalRef(fieldObj);
                break;
            }
            jclass parent = (jclass)env->CallObjectMethod(searchClass, getSuperclass);
            env->DeleteLocalRef(searchClass);
            searchClass = parent;
        }
        env->DeleteLocalRef(fieldName);
        if (searchClass)
            env->DeleteLocalRef(searchClass);
    }
}

// ============================================================================
//  JVM INIT
// ============================================================================

static bool InitJVM()
{
    if (s_jvm && s_env)
        return true;

    HMODULE jvmDll = GetModuleHandleA("jvm.dll");
    if (!jvmDll)
        return false;

    auto fnGetVMs = (JNI_GetCreatedJavaVMs_t)GetProcAddress(jvmDll, "JNI_GetCreatedJavaVMs");
    if (!fnGetVMs)
        return false;

    jsize vmCount = 0;
    if (fnGetVMs(&s_jvm, 1, &vmCount) != JNI_OK || vmCount == 0)
        return false;

    jint result = s_jvm->GetEnv((void **)&s_env, JNI_VERSION_1_8);
    if (result == JNI_EDETACHED)
    {
        if (s_jvm->AttachCurrentThread((void **)&s_env, nullptr) != JNI_OK)
            return false;
        s_attached = true;
    }
    else if (result != JNI_OK)
        return false;

    EspLog("JVM attached");

    s_classLoader = GetRenderThreadClassLoader(s_env);
    if (!s_classLoader)
    {
        EspLog("Failed to get classloader");
        return false;
    }

    jclass clClass = s_env->GetObjectClass(s_classLoader);
    s_loadClassMid = s_env->GetMethodID(clClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");

    return true;
}

// ============================================================================
//  BUILD CACHE
// ============================================================================

static bool BuildCache()
{
    if (s_cacheBuilt)
        return true;
    EspLog("Building ESP cache...");

    // Minecraft class
    jclass mcClass = LoadClass(s_env, "net.minecraft.class_310");
    if (!mcClass)
    {
        EspLog("MC class not found");
        return false;
    }

    s_mcInstanceField = s_env->GetStaticFieldID(mcClass, "field_1700", "Lnet/minecraft/class_310;");
    if (!s_mcInstanceField)
    {
        s_env->ExceptionClear();
        return false;
    }

    jobject mcInstance = s_env->GetStaticObjectField(mcClass, s_mcInstanceField);
    if (!mcInstance)
        return false;

    jclass mcObjClass = s_env->GetObjectClass(mcInstance);

    // Player
    s_mcPlayerField = s_env->GetFieldID(mcObjClass, "field_1724", "Lnet/minecraft/class_746;");
    if (!s_mcPlayerField)
    {
        s_env->ExceptionClear();
        EspLog("player field not found");
        return false;
    }

    // World
    s_mcWorldField = s_env->GetFieldID(mcObjClass, "field_1687", "Lnet/minecraft/class_638;");
    if (!s_mcWorldField)
    {
        s_env->ExceptionClear();
        EspLog("world field not found");
        return false;
    }

    // Entity base class
    s_entityClass = LoadClass(s_env, "net.minecraft.class_1297");
    if (!s_entityClass)
    {
        EspLog("Entity class not found");
        return false;
    }
    s_entityClass = (jclass)s_env->NewGlobalRef(s_entityClass);

    // Position methods
    s_getXMid = s_env->GetMethodID(s_entityClass, "method_23317", "()D");
    s_getYMid = s_env->GetMethodID(s_entityClass, "method_23318", "()D");
    s_getZMid = s_env->GetMethodID(s_entityClass, "method_23321", "()D");
    if (!s_getXMid || !s_getYMid || !s_getZMid)
    {
        s_env->ExceptionClear();
        EspLog("Position methods not found");
        return false;
    }
    EspLog("Position methods OK");

    // === PITCH ===
    s_pitchField = s_env->GetFieldID(s_entityClass, "field_6004", "F");
    if (s_pitchField)
        EspLog("Pitch field OK (field_6004)");
    else
    {
        s_env->ExceptionClear();
        EspLog("Pitch field not found");
    }

    // === YAW — try GetFieldID with multiple candidates ===
    const char *yawCandidates[] = {"field_5982", "field_6031", "field_5965", nullptr};
    for (int i = 0; yawCandidates[i]; i++)
    {
        s_yawField = s_env->GetFieldID(s_entityClass, yawCandidates[i], "F");
        if (s_yawField)
        {
            EspLog("Yaw field OK via GetFieldID: %s", yawCandidates[i]);
            break;
        }
        s_env->ExceptionClear();
    }

    // Yaw reflection fallback
    if (!s_yawField)
    {
        EspLog("Yaw GetFieldID failed, trying reflection...");
        jobject player = s_env->GetObjectField(mcInstance, s_mcPlayerField);
        if (player)
        {
            SetupYawReflection(s_env, player);
            ProbeRotationFields(s_env, player);
            s_env->DeleteLocalRef(player);
        }
    }

    // Eye height
    s_getEyeHeightMid = s_env->GetMethodID(s_entityClass, "method_18381", "()F");
    if (!s_getEyeHeightMid)
    {
        s_env->ExceptionClear();
        s_getEyeHeightMid = s_env->GetMethodID(s_entityClass, "method_17957", "()F");
        if (!s_getEyeHeightMid)
            s_env->ExceptionClear();
    }
    if (s_getEyeHeightMid)
        EspLog("Eye height method OK");
    else
        EspLog("Eye height not found, using default 1.8");

    // getName -> Text
    s_getNameMid = s_env->GetMethodID(s_entityClass, "method_5477", "()Lnet/minecraft/class_2561;");
    if (!s_getNameMid)
    {
        s_env->ExceptionClear();
    }

    // Text.getString
    jclass textClass = LoadClass(s_env, "net.minecraft.class_2561");
    if (textClass)
    {
        s_getStringMid = s_env->GetMethodID(textClass, "method_10851", "()Ljava/lang/String;");
        if (!s_getStringMid)
        {
            s_env->ExceptionClear();
            s_getStringMid = s_env->GetMethodID(textClass, "toString", "()Ljava/lang/String;");
            if (!s_getStringMid)
                s_env->ExceptionClear();
        }
    }

    // LivingEntity
    s_livingEntityClass = LoadClass(s_env, "net.minecraft.class_1309");
    if (s_livingEntityClass)
    {
        s_livingEntityClass = (jclass)s_env->NewGlobalRef(s_livingEntityClass);
        s_getHealthMid = s_env->GetMethodID(s_livingEntityClass, "method_6032", "()F");
        if (!s_getHealthMid)
            s_env->ExceptionClear();
        s_getMaxHealthMid = s_env->GetMethodID(s_livingEntityClass, "method_6063", "()F");
        if (!s_getMaxHealthMid)
            s_env->ExceptionClear();
    }

    // PlayerEntity
    s_playerEntityClass = LoadClass(s_env, "net.minecraft.class_1657");
    if (s_playerEntityClass)
        s_playerEntityClass = (jclass)s_env->NewGlobalRef(s_playerEntityClass);

    // Hostile
    const char *hostileClasses[] = {"net.minecraft.class_1588", "net.minecraft.class_1589", nullptr};
    for (int i = 0; hostileClasses[i]; i++)
    {
        s_monsterClass = LoadClass(s_env, hostileClasses[i]);
        if (s_monsterClass)
        {
            s_monsterClass = (jclass)s_env->NewGlobalRef(s_monsterClass);
            break;
        }
    }

    // Passive
    const char *passiveClasses[] = {"net.minecraft.class_1429", "net.minecraft.class_1296", nullptr};
    for (int i = 0; passiveClasses[i]; i++)
    {
        s_animalClass = LoadClass(s_env, passiveClasses[i]);
        if (s_animalClass)
        {
            s_animalClass = (jclass)s_env->NewGlobalRef(s_animalClass);
            break;
        }
    }

    // World entity iteration
    jobject world = s_env->GetObjectField(mcInstance, s_mcWorldField);
    if (!world)
    {
        EspLog("World null");
        return false;
    }

    jclass worldClass = s_env->GetObjectClass(world);

    struct
    {
        const char *name;
        const char *sig;
    } entityMethods[] = {
        {"method_18112", "()Ljava/lang/Iterable;"},
        {"method_18112", "()Ljava/util/List;"},
        {"method_18449", "()Ljava/util/List;"},
        {"method_18456", "()Ljava/lang/Iterable;"},
        {nullptr, nullptr}};

    for (int i = 0; entityMethods[i].name; i++)
    {
        s_getEntitiesMid = s_env->GetMethodID(worldClass, entityMethods[i].name, entityMethods[i].sig);
        if (s_getEntitiesMid)
        {
            EspLog("Entity method: %s %s", entityMethods[i].name, entityMethods[i].sig);
            break;
        }
        s_env->ExceptionClear();
    }

    if (!s_getEntitiesMid)
    {
        EspLog("No entity iteration method found");
        return false;
    }

    // Iterator
    jclass iterableClass = s_env->FindClass("java/lang/Iterable");
    if (iterableClass)
        s_iteratorMid = s_env->GetMethodID(iterableClass, "iterator", "()Ljava/util/Iterator;");
    if (!s_iteratorMid)
    {
        s_env->ExceptionClear();
        jclass listClass = s_env->FindClass("java/util/List");
        s_iteratorMid = s_env->GetMethodID(listClass, "iterator", "()Ljava/util/Iterator;");
    }

    jclass iteratorClass = s_env->FindClass("java/util/Iterator");
    s_hasNextMid = s_env->GetMethodID(iteratorClass, "hasNext", "()Z");
    s_nextMid = s_env->GetMethodID(iteratorClass, "next", "()Ljava/lang/Object;");

    // Test pitch/yaw
    jobject testPlayer = s_env->GetObjectField(mcInstance, s_mcPlayerField);
    if (testPlayer)
    {
        if (s_pitchField)
        {
            float p = s_env->GetFloatField(testPlayer, s_pitchField);
            EspLog("Test pitch: %.2f", p);
        }
        if (s_yawField)
        {
            float y = s_env->GetFloatField(testPlayer, s_yawField);
            EspLog("Test yaw (direct): %.2f", y);
        }
        else if (s_useReflYaw && s_yawReflField)
        {
            float y = s_env->CallFloatMethod(s_yawReflField, s_reflGetFloatMid, testPlayer);
            if (!s_env->ExceptionCheck())
                EspLog("Test yaw (reflection): %.2f", y);
            else
                s_env->ExceptionClear();
        }
        s_env->DeleteLocalRef(testPlayer);
    }

    s_mcClass = (jclass)s_env->NewGlobalRef(mcClass);
    s_cacheBuilt = true;

    s_env->DeleteLocalRef(world);
    s_env->DeleteLocalRef(mcInstance);
    s_env->DeleteLocalRef(mcClass);

    EspLog("ESP cache built OK");
    return true;
}

// ============================================================================
//  READ ENTITIES (JNI)
// ============================================================================

bool ESP_ReadEntities()
{
    Module *espMod = FindModule("Box ESP");
    if (!espMod || !espMod->enabled)
        return false;

    int updateFrames = GetModuleInt("Box ESP", "Update Frames");
    if (updateFrames < 1)
        updateFrames = 1;
    g_espData.frameCounter++;
    if (g_espData.frameCounter % updateFrames != 0)
        return g_espData.valid;

    if (!InitJVM())
        return false;
    if (!BuildCache())
        return false;

    int maxRange = GetModuleInt("Box ESP", "Range");
    bool wantPlayers = GetModuleBool("Box ESP", "Players");
    bool wantHostile = GetModuleBool("Box ESP", "Hostile Mobs");
    bool wantPassive = GetModuleBool("Box ESP", "Passive Mobs");

    jobject mcInstance = s_env->GetStaticObjectField(s_mcClass, s_mcInstanceField);
    if (!mcInstance)
        return false;

    jobject player = s_env->GetObjectField(mcInstance, s_mcPlayerField);
    if (!player)
    {
        s_env->DeleteLocalRef(mcInstance);
        return false;
    }

    // Player position
    double px = s_env->CallDoubleMethod(player, s_getXMid);
    double py = s_env->CallDoubleMethod(player, s_getYMid);
    double pz = s_env->CallDoubleMethod(player, s_getZMid);
    if (s_env->ExceptionCheck())
    {
        s_env->ExceptionClear();
        s_env->DeleteLocalRef(player);
        s_env->DeleteLocalRef(mcInstance);
        return false;
    }

    // Camera angles
    float pitch = 0, yaw = 0;
    if (s_pitchField)
        pitch = s_env->GetFloatField(player, s_pitchField);
    if (s_yawField)
        yaw = s_env->GetFloatField(player, s_yawField);
    else if (s_useReflYaw && s_yawReflField && s_reflGetFloatMid)
    {
        yaw = s_env->CallFloatMethod(s_yawReflField, s_reflGetFloatMid, player);
        if (s_env->ExceptionCheck())
        {
            s_env->ExceptionClear();
            yaw = 0;
        }
    }

    // Eye height
    float eyeH = 1.62f;
    if (s_getEyeHeightMid)
    {
        eyeH = s_env->CallFloatMethod(player, s_getEyeHeightMid);
        if (s_env->ExceptionCheck())
        {
            s_env->ExceptionClear();
            eyeH = 1.62f;
        }
    }

    g_espData.cameraX = px;
    g_espData.cameraY = py + eyeH;
    g_espData.cameraZ = pz;
    g_espData.cameraPitch = pitch;
    g_espData.cameraYaw = yaw;
    g_espData.fov = 70.0f;

    // Screen size from overlay window
    HWND overlayWnd = FindWindowW(L"MCOverlayWnd", nullptr);
    if (overlayWnd)
    {
        RECT rc;
        GetClientRect(overlayWnd, &rc);
        g_espData.screenWidth = rc.right - rc.left;
        g_espData.screenHeight = rc.bottom - rc.top;
    }
    else
    {
        g_espData.screenWidth = 1920;
        g_espData.screenHeight = 1080;
    }

    // World
    jobject world = s_env->GetObjectField(mcInstance, s_mcWorldField);
    if (!world)
    {
        s_env->DeleteLocalRef(player);
        s_env->DeleteLocalRef(mcInstance);
        return false;
    }

    jobject entities = s_env->CallObjectMethod(world, s_getEntitiesMid);
    if (!entities || s_env->ExceptionCheck())
    {
        s_env->ExceptionClear();
        s_env->DeleteLocalRef(world);
        s_env->DeleteLocalRef(player);
        s_env->DeleteLocalRef(mcInstance);
        return false;
    }

    jobject iterator = s_env->CallObjectMethod(entities, s_iteratorMid);
    if (!iterator || s_env->ExceptionCheck())
    {
        s_env->ExceptionClear();
        s_env->DeleteLocalRef(entities);
        s_env->DeleteLocalRef(world);
        s_env->DeleteLocalRef(player);
        s_env->DeleteLocalRef(mcInstance);
        return false;
    }

    g_espData.entities.clear();
    int entityCount = 0;
    int maxEntities = 200;

    while (s_env->CallBooleanMethod(iterator, s_hasNextMid) && entityCount < maxEntities)
    {
        jobject entity = s_env->CallObjectMethod(iterator, s_nextMid);
        if (!entity)
            continue;

        // Skip self
        if (s_env->IsSameObject(entity, player))
        {
            s_env->DeleteLocalRef(entity);
            continue;
        }

        // Type
        std::string entityType = "unknown";
        bool include = false;

        if (s_playerEntityClass && s_env->IsInstanceOf(entity, s_playerEntityClass))
        {
            entityType = "player";
            include = wantPlayers;
        }
        else if (s_monsterClass && s_env->IsInstanceOf(entity, s_monsterClass))
        {
            entityType = "hostile";
            include = wantHostile;
        }
        else if (s_animalClass && s_env->IsInstanceOf(entity, s_animalClass))
        {
            entityType = "passive";
            include = wantPassive;
        }
        else if (s_livingEntityClass && s_env->IsInstanceOf(entity, s_livingEntityClass))
        {
            entityType = "passive";
            include = wantPassive;
        }

        if (!include)
        {
            s_env->DeleteLocalRef(entity);
            continue;
        }

        // Position
        double ex = s_env->CallDoubleMethod(entity, s_getXMid);
        double ey = s_env->CallDoubleMethod(entity, s_getYMid);
        double ez = s_env->CallDoubleMethod(entity, s_getZMid);
        if (s_env->ExceptionCheck())
        {
            s_env->ExceptionClear();
            s_env->DeleteLocalRef(entity);
            continue;
        }

        // Distance
        double dx = ex - px, dy = ey - py, dz = ez - pz;
        double dist = sqrt(dx * dx + dy * dy + dz * dz);
        if (dist > maxRange)
        {
            s_env->DeleteLocalRef(entity);
            continue;
        }

        EntityData ed;
        ed.x = ex;
        ed.y = ey;
        ed.z = ez;
        ed.distance = dist;
        ed.type = entityType;
        ed.isPlayer = (entityType == "player");
        ed.onScreen = false;

        // Eye height
        ed.eyeHeight = 1.8;
        if (s_getEyeHeightMid)
        {
            float eh = s_env->CallFloatMethod(entity, s_getEyeHeightMid);
            if (!s_env->ExceptionCheck())
                ed.eyeHeight = eh;
            else
                s_env->ExceptionClear();
        }

        // Health
        ed.health = 0;
        ed.maxHealth = 0;
        if (s_livingEntityClass && s_env->IsInstanceOf(entity, s_livingEntityClass))
        {
            if (s_getHealthMid)
            {
                ed.health = s_env->CallFloatMethod(entity, s_getHealthMid);
                if (s_env->ExceptionCheck())
                {
                    s_env->ExceptionClear();
                    ed.health = 0;
                }
            }
            if (s_getMaxHealthMid)
            {
                ed.maxHealth = s_env->CallFloatMethod(entity, s_getMaxHealthMid);
                if (s_env->ExceptionCheck())
                {
                    s_env->ExceptionClear();
                    ed.maxHealth = 20;
                }
            }
        }

        // Name
        ed.name = "";
        if (s_getNameMid && s_getStringMid)
        {
            jobject nameText = s_env->CallObjectMethod(entity, s_getNameMid);
            if (nameText && !s_env->ExceptionCheck())
            {
                jstring nameJStr = (jstring)s_env->CallObjectMethod(nameText, s_getStringMid);
                if (nameJStr && !s_env->ExceptionCheck())
                {
                    const char *c = s_env->GetStringUTFChars(nameJStr, nullptr);
                    if (c)
                    {
                        ed.name = c;
                        s_env->ReleaseStringUTFChars(nameJStr, c);
                    }
                    s_env->DeleteLocalRef(nameJStr);
                }
                else
                    s_env->ExceptionClear();
                s_env->DeleteLocalRef(nameText);
            }
            else
                s_env->ExceptionClear();
        }

        g_espData.entities.push_back(ed);
        entityCount++;
        s_env->DeleteLocalRef(entity);
    }

    g_espData.valid = true;

    s_env->DeleteLocalRef(iterator);
    s_env->DeleteLocalRef(entities);
    s_env->DeleteLocalRef(world);
    s_env->DeleteLocalRef(player);
    s_env->DeleteLocalRef(mcInstance);

    return true;
}

// ============================================================================
//  WORLD TO SCREEN PROJECTION
// ============================================================================

static bool WorldToScreen(double worldX, double worldY, double worldZ,
                          float &screenX, float &screenY,
                          double camX, double camY, double camZ,
                          float yaw, float pitch, float fov,
                          int scrW, int scrH)
{
    double dx = worldX - camX;
    double dy = worldY - camY;
    double dz = worldZ - camZ;

    // NO +180 — that was inverting the depth axis
    double yawRad = yaw * 3.14159265358979 / 180.0;
    double pitchRad = pitch * 3.14159265358979 / 180.0;

    double cosYaw = cos(yawRad);
    double sinYaw = sin(yawRad);
    double cosPitch = cos(pitchRad);
    double sinPitch = sin(pitchRad);

    // Minecraft camera basis vectors:
    //   right   = (-cosYaw, 0, -sinYaw)
    //   up      = (0, 1, 0)           (before pitch)
    //   forward = (-sinYaw, 0,  cosYaw)
    //
    // Project delta onto each axis:
    double rx = -dx * cosYaw - dz * sinYaw; // right component
    double ry = dy;                         // up component
    double rz = -dx * sinYaw + dz * cosYaw; // forward (depth) component

    // Pitch rotation around camera X axis (unchanged — this part was correct)
    double rx2 = rx;
    double ry2 = ry * cosPitch + rz * sinPitch;
    double rz2 = -ry * sinPitch + rz * cosPitch;

    // Behind camera
    if (rz2 <= 0.1)
        return false;

    double fovRad = fov * 3.14159265358979 / 180.0;
    double tanHalfFov = tan(fovRad / 2.0);
    double aspect = (double)scrW / (double)scrH;

    double ndcX = rx2 / (rz2 * tanHalfFov * aspect);
    double ndcY = ry2 / (rz2 * tanHalfFov);

    screenX = (float)(scrW * 0.5 * (1.0 + ndcX));
    screenY = (float)(scrH * 0.5 * (1.0 - ndcY));

    return true;
}

void ESP_ProjectEntities()
{
    if (!g_espData.valid)
        return;

    for (auto &ent : g_espData.entities)
    {
        float sx1, sy1, sx2, sy2;

        bool feetOk = WorldToScreen(
            ent.x, ent.y, ent.z, sx1, sy1,
            g_espData.cameraX, g_espData.cameraY, g_espData.cameraZ,
            g_espData.cameraYaw, g_espData.cameraPitch, g_espData.fov,
            g_espData.screenWidth, g_espData.screenHeight);

        bool headOk = WorldToScreen(
            ent.x, ent.y + ent.eyeHeight + 0.2, ent.z, sx2, sy2,
            g_espData.cameraX, g_espData.cameraY, g_espData.cameraZ,
            g_espData.cameraYaw, g_espData.cameraPitch, g_espData.fov,
            g_espData.screenWidth, g_espData.screenHeight);

        if (feetOk && headOk)
        {
            ent.screenX = sx1;
            ent.screenY = sy1;
            ent.screenTopX = sx2;
            ent.screenTopY = sy2;
            ent.onScreen = true;
        }
        else
        {
            ent.onScreen = false;
        }
    }
}

// ============================================================================
//  RENDERING
// ============================================================================

static void CreateESPFont(IDWriteFactory *dw)
{
    if (s_espFontCreated)
        return;
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                         11.0f, L"en-us", &s_espFont);
    s_espFontCreated = true;
}

void ESP_Render(ID2D1HwndRenderTarget *rt, IDWriteFactory *dwFactory)
{
    Module *espMod = FindModule("Box ESP");
    if (!espMod || !espMod->enabled)
        return;
    if (!g_espData.valid)
        return;

    CreateESPFont(dwFactory);

    bool showName = GetModuleBool("Box ESP", "Show Name");
    bool showDist = GetModuleBool("Box ESP", "Show Distance");
    bool showHealth = GetModuleBool("Box ESP", "Show Health");
    bool showPlayers = GetModuleBool("Box ESP", "Players");
    bool showHostile = GetModuleBool("Box ESP", "Hostile Mobs");
    bool showPassive = GetModuleBool("Box ESP", "Passive Mobs");
    Color4 boxColor = GetModuleColor("Box ESP", "Box Color");

    ID2D1SolidColorBrush *boxBrush = nullptr;
    ID2D1SolidColorBrush *bgBrush = nullptr;
    ID2D1SolidColorBrush *textBrush = nullptr;
    ID2D1SolidColorBrush *healthBgBrush = nullptr;

    rt->CreateSolidColorBrush(D2D1::ColorF(boxColor.r, boxColor.g, boxColor.b, boxColor.a), &boxBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.5f), &bgBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f), &textBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.15f, 0.15f, 0.15f, 0.7f), &healthBgBrush);

    for (auto &ent : g_espData.entities)
    {
        if (!ent.onScreen)
            continue;

        if (ent.type == "player" && !showPlayers)
            continue;
        if (ent.type == "hostile" && !showHostile)
            continue;
        if (ent.type == "passive" && !showPassive)
            continue;

        float boxH = fabsf(ent.screenY - ent.screenTopY);
        if (boxH < 4.0f)
            continue;

        float boxW = boxH * 0.45f;
        float left = ent.screenX - boxW / 2.0f;
        float top = ent.screenTopY;
        float right = ent.screenX + boxW / 2.0f;
        float bottom = ent.screenY;

        if (right < 0 || left > g_espData.screenWidth)
            continue;
        if (bottom < 0 || top > g_espData.screenHeight)
            continue;

        // Outline + box
        rt->DrawRectangle(D2D1::RectF(left - 1, top - 1, right + 1, bottom + 1), bgBrush, 0.8f);
        rt->DrawRectangle(D2D1::RectF(left, top, right, bottom), boxBrush, 1.5f);

        float infoY = top - 2.0f;

        // Name
        if (showName && !ent.name.empty())
        {
            wchar_t wName[128];
            mbstowcs(wName, ent.name.c_str(), 128);
            int nameLen = (int)wcslen(wName);
            float textW = nameLen * 6.5f;
            float textH = 14.0f;
            float textX = ent.screenX - textW / 2.0f;
            infoY -= textH + 2;
            rt->FillRectangle(D2D1::RectF(textX - 2, infoY, textX + textW + 2, infoY + textH), bgBrush);
            rt->DrawText(wName, nameLen, s_espFont,
                         D2D1::RectF(textX, infoY, textX + textW, infoY + textH), textBrush);
        }

        // Distance
        if (showDist)
        {
            wchar_t distText[32];
            swprintf(distText, 32, L"%.0fm", ent.distance);
            int distLen = (int)wcslen(distText);
            float textW = distLen * 6.5f;
            float textH = 14.0f;
            float textX = ent.screenX - textW / 2.0f;
            infoY -= textH + 1;
            rt->FillRectangle(D2D1::RectF(textX - 2, infoY, textX + textW + 2, infoY + textH), bgBrush);
            rt->DrawText(distText, distLen, s_espFont,
                         D2D1::RectF(textX, infoY, textX + textW, infoY + textH), textBrush);
        }

        // Health bar
        if (showHealth && ent.maxHealth > 0)
        {
            float barW = 3.0f;
            float barLeft = left - barW - 3.0f;
            float barH = bottom - top;
            float healthFrac = ent.health / ent.maxHealth;
            if (healthFrac < 0)
                healthFrac = 0;
            if (healthFrac > 1)
                healthFrac = 1;
            float filledH = barH * healthFrac;

            rt->FillRectangle(D2D1::RectF(barLeft, top, barLeft + barW, bottom), healthBgBrush);

            float r = (healthFrac < 0.5f) ? 1.0f : (1.0f - (healthFrac - 0.5f) * 2.0f);
            float g = (healthFrac > 0.5f) ? 1.0f : (healthFrac * 2.0f);
            ID2D1SolidColorBrush *hBrush = nullptr;
            rt->CreateSolidColorBrush(D2D1::ColorF(r, g, 0.1f, 0.9f), &hBrush);
            if (hBrush)
            {
                rt->FillRectangle(D2D1::RectF(barLeft, bottom - filledH, barLeft + barW, bottom), hBrush);
                hBrush->Release();
            }
        }
    }

    if (boxBrush)
        boxBrush->Release();
    if (bgBrush)
        bgBrush->Release();
    if (textBrush)
        textBrush->Release();
    if (healthBgBrush)
        healthBgBrush->Release();
}