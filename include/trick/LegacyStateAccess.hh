/*
    PURPOSE: (Immediate state access for legacy runtime clients.)
    ICG: (No)
*/
#ifndef TRICK_LEGACY_STATE_ACCESS_HH
#define TRICK_LEGACY_STATE_ACCESS_HH

#ifndef SWIG
#include "trick/value.h"

namespace Trick
{
    namespace LegacyStateAccess
    {
        // Preserve the existing var_set return codes. A failed conversion or
        // assignment is distinct from a missing name or denied input.
        enum class Status
        {
            success           = 0,
            input_denied      = 1,
            not_found         = 2,
            assignment_failed = 3
        };

        // Resolve against the current MemoryManager on the calling thread.
        // No synchronization or lifetime extension of model storage is provided.
        bool exists(const char* path);
        Status assign(const char* path, V_DATA value, const char* units = nullptr);
    }
}
#endif

#endif
