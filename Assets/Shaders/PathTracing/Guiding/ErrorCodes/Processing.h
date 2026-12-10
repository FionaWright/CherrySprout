#ifndef H_ALLOCATOR_ERROR_PROCESSING_H
#define H_ALLOCATOR_ERROR_PROCESSING_H

#include "Utils/HlslGlue.h"

// ============ Enum
#   define DEFINE_ERROR_CODE(code) e##code ,

enum class AllocatorErrorCodes : hlsl::uint
{
    eNoError = 0,
#include "PathTracing/Guiding/ErrorCodes/ErrorCodes.h"
    eCount
};

#undef DEFINE_ERROR_CODE
// ============

// ============ Strings
#ifdef __cplusplus

#include <vector>

#   define DEFINE_ERROR_CODE(code) #code ,

static const std::vector<const char*> s_allocatorErrorCodeNames =
{
    "No Error",
#include "PathTracing/Guiding/ErrorCodes/ErrorCodes.h"
    "N/A"
};

#endif
// ============

#endif