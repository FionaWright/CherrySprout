#ifndef H_OUTPUT_COLOR_MACROS_H
#define H_OUTPUT_COLOR_MACROS_H

#include "PathTracing/Debug/PathDumper.hlsli"

#if FEAT_DBG_D(OutputColor) && defined(PT_BUFFERS_DEFINED)

#include "PathTracing/Debug/Internal/OutputColor.h"
#include "PathTracing/Debug/OutputColorRemap.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"
#include "PathTracing/Debug/Globals.hlsli"

[noinline]
void dbgOutput3(float value_x, float value_y, float value_z, uint index)
{
    if (!gDebugOutputEnabled)
        return;

    float3 value = float3(value_x, value_y, value_z);

    if (gDebugDumpOutputsEnabled)
        DBG_PATH_DUMP_DEBUG_OUTPUT(value, index);

    if (!FEAT_DBG(OutputColor) || gDebugSettings.OutputColorIdx == (uint)DebugOutputIndex::eDebugOutput_Disabled)
        return;

    if (index != gDebugSettings.OutputColorIdx)
        return;

    if (gDebugValueFound)
        return;

    if (gDebugSettings.ChosenRayDepth != -1 && gDebugSettings.ChosenRayDepth != gDebugCurrentRayDepth)
        return;

    DBG_OUTPUT_COLOR_REMAP(value);

    gDebugValueFound = true;
    gDebugValue = value;
}

[noinline]
void dbgOutput3Force(float value_x, float value_y, float value_z)
{
    if (!gDebugOutputEnabled)
        return;

    float3 value = float3(value_x, value_y, value_z);

    DBG_PATH_DUMP_FORCED_OUTPUT(value);

    if (!FEAT_DBG(OutputColor))
        return;

    if (gDebugSettings.ChosenRayDepth != -1 && gDebugSettings.ChosenRayDepth != gDebugCurrentRayDepth)
        return;

    DBG_OUTPUT_COLOR_REMAP(value);

    gDebugValueFound = true;
    gDebugValue = value;
}

#define DBG_OUTPUT_SET_INTERNAL(output, setWhenNotFound) \
{ \
    if (FEAT_DBG(OutputColor) && \
        gDebugSettings.OutputColorIdx != 0 && \
            (setWhenNotFound || gDebugValueFound)) \
    { \
        output = gDebugValue; \
        gDebugValueFound = false; \
    } \
} \

#    define _DBG_OUTPUT3(value, label) dbgOutput3(value.x, value.y, value.z, (uint)DebugOutputIndex::eDebugOutput_##label);
#    define DBG_OUTPUT3(value, label) _DBG_OUTPUT3(float3(value), label)
#    define DBG_OUTPUT2(value, label) _DBG_OUTPUT3(float3(float2(value).xy, 0), label)
#    define DBG_OUTPUT1(value, label) _DBG_OUTPUT3(float3(value, value, value), label)
#    define _DBG_FORCE_OUTPUT3(value) { dbgOutput3Force(value.x, value.y, value.z); }
#    define DBG_FORCE_OUTPUT3(value) _DBG_FORCE_OUTPUT3(float3(value))
#    define DBG_FORCE_OUTPUT2(value) _DBG_FORCE_OUTPUT3(float3(float2(value).xy, 0))
#    define DBG_FORCE_OUTPUT1(value) _DBG_FORCE_OUTPUT3(float3(value, value, value))

#    define DBG_OUTPUT_SET_IF_FOUND(output) DBG_OUTPUT_SET_INTERNAL(output, false);
#    define DBG_OUTPUT_SET(output) DBG_OUTPUT_SET_INTERNAL(output, true);
#    define DBG_OUTPUT_RESET() { gDebugValueFound = false; gDebugValue = NAN; }

#    define DBG_OUTPUT_ENABLE() { gDebugOutputEnabled = true; }
#    define DBG_OUTPUT_DISABLE() { gDebugOutputEnabled = false; }
#    define DBG_OUTPUT_DUMP_ENABLE() { gDebugDumpOutputsEnabled = true; }
#    define DBG_OUTPUT_DUMP_DISABLE() { gDebugDumpOutputsEnabled = false; }

#elif FEAT_DBG_D(PathDumper)

#include "PathTracing/Debug/Internal/OutputColor.h"
#include "PathTracing/FeatFlags/FeatFlags.hlsli"
#include "PathTracing/Debug/Globals.hlsli"
#include "PathTracing/Debug/PathDumper.hlsli"

#    define DBG_OUTPUT3(value, label) { if (gDebugOutputEnabled && gDebugDumpOutputsEnabled) DBG_PATH_DUMP_DEBUG_OUTPUT(value, (uint)DebugOutputIndex::eDebugOutput_##label); }
#    define DBG_OUTPUT2(value, label) DBG_OUTPUT3(float3(float2(value).xy, 0), label)
#    define DBG_OUTPUT1(value, label) DBG_OUTPUT3(float3(value, value, value), label)
#    define _DBG_FORCE_OUTPUT3(value) DBG_PATH_DUMP_FORCED_OUTPUT(value)
#    define DBG_FORCE_OUTPUT3(value) _DBG_FORCE_OUTPUT3(float3(value))
#    define DBG_FORCE_OUTPUT2(value) _DBG_FORCE_OUTPUT3(float3(float2(value).xy, 0))
#    define DBG_FORCE_OUTPUT1(value) _DBG_FORCE_OUTPUT3(float3(value, value, value))

#    define DBG_OUTPUT_SET_IF_FOUND(output)
#    define DBG_OUTPUT_SET(output)
#    define DBG_OUTPUT_RESET()

#    define DBG_OUTPUT_ENABLE() { gDebugOutputEnabled = true; }
#    define DBG_OUTPUT_DISABLE() { gDebugOutputEnabled = false; }
#    define DBG_OUTPUT_DUMP_ENABLE() { gDebugDumpOutputsEnabled = true; }
#    define DBG_OUTPUT_DUMP_DISABLE() { gDebugDumpOutputsEnabled = false; }

#else

#    define DBG_OUTPUT3(value, label)
#    define DBG_OUTPUT2(value, label)
#    define DBG_OUTPUT1(value, label)
#    define _DBG_FORCE_OUTPUT3(value)
#    define DBG_FORCE_OUTPUT3(value) 
#    define DBG_FORCE_OUTPUT2(value)
#    define DBG_FORCE_OUTPUT1(value)

#    define DBG_OUTPUT_SET_IF_FOUND(output)
#    define DBG_OUTPUT_SET(output)
#    define DBG_OUTPUT_RESET()

#    define DBG_OUTPUT_ENABLE()
#    define DBG_OUTPUT_DISABLE()
#    define DBG_OUTPUT_DUMP_ENABLE()
#    define DBG_OUTPUT_DUMP_DISABLE()

#endif

#endif