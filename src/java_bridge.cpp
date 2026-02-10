#include "java_bridge.h"
#include "../include/jni.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef jint(JNICALL *JNI_GetCreatedJavaVMs_t)(JavaVM **, jsize, jsize *);

static JavaVM *g_jvm = nullptr;
static JNIEnv *g_env = nullptr;
static bool g_attached = false;
static bool g_cacheValid = false;

static jobject g_classLoader = nullptr;
static jmethodID g_loadClassMid = nullptr;

static jclass g_mcClass = nullptr;
static jfieldID g_instanceField = nullptr;
static jfieldID g_playerField = nullptr;
static jmethodID g_getXMid = nullptr;
static jmethodID g_getYMid = nullptr;
static jmethodID g_getZMid = nullptr;

// Pitch/Yaw via GetFieldID
static jfieldID g_pitchField = nullptr;
static jfieldID g_yawField = nullptr;

// Yaw reflection fallback
static jobject g_yawReflField = nullptr;  // java.lang.reflect.Field global ref
static jmethodID g_getFloatMid = nullptr; // Field.getFloat(Object)
static bool g_useReflYaw = false;

static FILE *g_log = nullptr;

static void Log(const char *fmt, ...)
{
    if (!g_log)
        g_log = fopen("D:\\Vyra\\Vyra\\mc_overlay_log.txt", "w");
    if (g_log)
    {
        va_list args;
        va_start(args, fmt);
        vfprintf(g_log, fmt, args);
        va_end(args);
        fprintf(g_log, "\n");
        fflush(g_log);
    }
}

static jobject GetRenderThreadClassLoader(JNIEnv *env)
{
    jclass threadClass = env->FindClass("java/lang/Thread");
    if (!threadClass)
        return nullptr;

    jmethodID getAllTraces = env->GetStaticMethodID(threadClass,
                                                    "getAllStackTraces", "()Ljava/util/Map;");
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
    if (!g_classLoader || !g_loadClassMid)
        return nullptr;
    jstring nameStr = env->NewStringUTF(dotName);
    if (!nameStr)
        return nullptr;
    jobject result = env->CallObjectMethod(g_classLoader, g_loadClassMid, nameStr);
    env->DeleteLocalRef(nameStr);
    if (env->ExceptionCheck())
    {
        env->ExceptionClear();
        return nullptr;
    }
    return (jclass)result;
}

static void SetupYawReflection(JNIEnv *env, jobject player, jclass playerClass)
{
    Log("Yaw GetFieldID failed, trying reflection...");

    jclass classClass = env->FindClass("java/lang/Class");
    jmethodID getSuperclass = env->GetMethodID(classClass, "getSuperclass", "()Ljava/lang/Class;");
    jmethodID getDeclaredField = env->GetMethodID(classClass, "getDeclaredField",
                                                  "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
    jclass fieldClass = env->FindClass("java/lang/reflect/Field");
    jmethodID setAccessible = env->GetMethodID(fieldClass, "setAccessible", "(Z)V");
    jmethodID getFloat = env->GetMethodID(fieldClass, "getFloat", "(Ljava/lang/Object;)F");

    const char *yawCandidates[] = {"field_5982", "field_6031", "field_5965", nullptr};

    for (int n = 0; yawCandidates[n] && !g_yawReflField; n++)
    {
        jstring fieldName = env->NewStringUTF(yawCandidates[n]);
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
                    Log("Reflection yaw found: %s = %.2f (depth %d)", yawCandidates[n], testVal, depth);
                    g_yawReflField = env->NewGlobalRef(fieldObj);
                    g_getFloatMid = getFloat;
                    g_useReflYaw = true;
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

    if (!g_useReflYaw)
        Log("WARNING: Yaw not found via reflection either!");
}

// Probe all 4 float rotation fields and log their values for identification
static void ProbeRotationFields(JNIEnv *env, jobject player, jclass playerClass)
{
    jclass classClass = env->FindClass("java/lang/Class");
    jmethodID getSuperclass = env->GetMethodID(classClass, "getSuperclass", "()Ljava/lang/Class;");
    jmethodID getDeclaredField = env->GetMethodID(classClass, "getDeclaredField",
                                                  "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
    jclass fieldClass = env->FindClass("java/lang/reflect/Field");
    jmethodID setAccessible = env->GetMethodID(fieldClass, "setAccessible", "(Z)V");
    jmethodID getFloat = env->GetMethodID(fieldClass, "getFloat", "(Ljava/lang/Object;)F");

    const char *candidates[] = {"field_6031", "field_5965", "field_5982", "field_6004", nullptr};

    Log("=== Probing rotation float fields ===");
    for (int n = 0; candidates[n]; n++)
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

                float val = env->CallFloatMethod(fieldObj, getFloat, player);
                if (!env->ExceptionCheck())
                {
                    Log("  %s = %.4f (depth %d)", candidates[n], val, depth);
                }
                else
                {
                    env->ExceptionClear();
                    Log("  %s = ERROR (depth %d)", candidates[n], depth);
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

static bool TryBuildCache(JNIEnv *env)
{
    Log("Building cache...");

    jclass mcClass = LoadClass(env, "net.minecraft.class_310");
    if (!mcClass)
    {
        Log("Failed to load Minecraft class");
        return false;
    }

    g_instanceField = env->GetStaticFieldID(mcClass, "field_1700", "Lnet/minecraft/class_310;");
    if (!g_instanceField)
    {
        env->ExceptionClear();
        Log("instance field not found");
        return false;
    }

    jobject mcInstance = env->GetStaticObjectField(mcClass, g_instanceField);
    if (!mcInstance)
    {
        Log("instance is null");
        return false;
    }

    jclass mcObjClass = env->GetObjectClass(mcInstance);
    g_playerField = env->GetFieldID(mcObjClass, "field_1724", "Lnet/minecraft/class_746;");
    if (!g_playerField)
    {
        env->ExceptionClear();
        Log("player field not found");
        return false;
    }

    jobject player = env->GetObjectField(mcInstance, g_playerField);
    if (!player)
    {
        Log("player null - not in world yet");
        return false;
    }

    jclass playerClass = env->GetObjectClass(player);

    // Position methods
    g_getXMid = env->GetMethodID(playerClass, "method_23317", "()D");
    if (!g_getXMid)
    {
        env->ExceptionClear();
        return false;
    }
    g_getYMid = env->GetMethodID(playerClass, "method_23318", "()D");
    if (!g_getYMid)
    {
        env->ExceptionClear();
        return false;
    }
    g_getZMid = env->GetMethodID(playerClass, "method_23321", "()D");
    if (!g_getZMid)
    {
        env->ExceptionClear();
        return false;
    }

    double x = env->CallDoubleMethod(player, g_getXMid);
    double y = env->CallDoubleMethod(player, g_getYMid);
    double z = env->CallDoubleMethod(player, g_getZMid);
    if (env->ExceptionCheck())
    {
        env->ExceptionClear();
        return false;
    }
    Log("Cache built! Coords: %.1f, %.1f, %.1f", x, y, z);

    // === PITCH FIELD ===
    g_pitchField = env->GetFieldID(playerClass, "field_6004", "F");
    if (!g_pitchField)
    {
        env->ExceptionClear();
        Log("pitch field not found via GetFieldID");
    }
    else
    {
        float p = env->GetFloatField(player, g_pitchField);
        Log("Pitch field OK: %.2f", p);
    }

    // === YAW FIELD ===
    const char *yawCandidates[] = {"field_5982", "field_6031", "field_5965", nullptr};
    for (int i = 0; yawCandidates[i]; i++)
    {
        g_yawField = env->GetFieldID(playerClass, yawCandidates[i], "F");
        if (g_yawField)
        {
            float yawVal = env->GetFloatField(player, g_yawField);
            Log("Yaw field OK via GetFieldID: %s = %.2f", yawCandidates[i], yawVal);
            break;
        }
        env->ExceptionClear();
    }

    // If GetFieldID failed, try reflection
    if (!g_yawField)
    {
        SetupYawReflection(env, player, playerClass);
    }

    // Probe all rotation fields for diagnostic
    ProbeRotationFields(env, player, playerClass);

    g_mcClass = (jclass)env->NewGlobalRef(mcClass);
    g_cacheValid = true;

    env->DeleteLocalRef(player);
    env->DeleteLocalRef(mcInstance);
    env->DeleteLocalRef(mcClass);
    return true;
}

bool JavaBridge_Init()
{
    HMODULE jvmDll = GetModuleHandleA("jvm.dll");
    if (!jvmDll)
        return false;

    auto fnGetVMs = (JNI_GetCreatedJavaVMs_t)GetProcAddress(jvmDll, "JNI_GetCreatedJavaVMs");
    if (!fnGetVMs)
        return false;

    jsize vmCount = 0;
    if (fnGetVMs(&g_jvm, 1, &vmCount) != JNI_OK || vmCount == 0)
        return false;

    if (g_jvm->AttachCurrentThread((void **)&g_env, nullptr) != JNI_OK)
        return false;
    g_attached = true;
    Log("JVM attached");

    g_classLoader = GetRenderThreadClassLoader(g_env);
    if (!g_classLoader)
    {
        Log("Failed to get classloader");
        return false;
    }

    jclass clClass = g_env->GetObjectClass(g_classLoader);
    g_loadClassMid = g_env->GetMethodID(clClass, "loadClass",
                                        "(Ljava/lang/String;)Ljava/lang/Class;");

    Log("Init complete");
    return true;
}

void JavaBridge_Shutdown()
{
    if (g_mcClass && g_env)
    {
        g_env->DeleteGlobalRef(g_mcClass);
        g_mcClass = nullptr;
    }
    if (g_yawReflField && g_env)
    {
        g_env->DeleteGlobalRef(g_yawReflField);
        g_yawReflField = nullptr;
    }
    if (g_classLoader && g_env)
    {
        g_env->DeleteGlobalRef(g_classLoader);
        g_classLoader = nullptr;
    }
    g_cacheValid = false;
    g_instanceField = nullptr;
    g_playerField = nullptr;
    g_getXMid = nullptr;
    g_getYMid = nullptr;
    g_getZMid = nullptr;
    g_pitchField = nullptr;
    g_yawField = nullptr;
    g_useReflYaw = false;
    g_getFloatMid = nullptr;
    if (g_jvm && g_attached)
    {
        g_jvm->DetachCurrentThread();
        g_attached = false;
    }
    if (g_log)
    {
        fclose(g_log);
        g_log = nullptr;
    }
    g_env = nullptr;
    g_jvm = nullptr;
}

PlayerCoords JavaBridge_GetCoords()
{
    PlayerCoords result = {0, 0, 0, 0, 0, false};
    if (!g_env)
        return result;

    if (!g_cacheValid)
    {
        if (!TryBuildCache(g_env))
            return result;
    }

    jobject mcInstance = g_env->GetStaticObjectField(g_mcClass, g_instanceField);
    if (!mcInstance)
        return result;

    jobject player = g_env->GetObjectField(mcInstance, g_playerField);
    if (!player)
    {
        g_env->DeleteLocalRef(mcInstance);
        return result;
    }

    result.x = g_env->CallDoubleMethod(player, g_getXMid);
    result.y = g_env->CallDoubleMethod(player, g_getYMid);
    result.z = g_env->CallDoubleMethod(player, g_getZMid);

    if (g_env->ExceptionCheck())
    {
        g_env->ExceptionClear();
        g_env->DeleteLocalRef(player);
        g_env->DeleteLocalRef(mcInstance);
        return {0, 0, 0, 0, 0, false};
    }

    // Read pitch
    if (g_pitchField)
    {
        result.pitch = g_env->GetFloatField(player, g_pitchField);
    }

    // Read yaw (direct field or reflection)
    if (g_yawField)
    {
        result.yaw = g_env->GetFloatField(player, g_yawField);
    }
    else if (g_useReflYaw && g_yawReflField && g_getFloatMid)
    {
        result.yaw = g_env->CallFloatMethod(g_yawReflField, g_getFloatMid, player);
        if (g_env->ExceptionCheck())
        {
            g_env->ExceptionClear();
            result.yaw = 0;
        }
    }

    result.valid = true;
    g_env->DeleteLocalRef(player);
    g_env->DeleteLocalRef(mcInstance);
    return result;
}