#include "trick/LegacyStateAccess.hh"

#include "trick/memorymanager_c_intf.h"

#include <cstdlib>
#include <memory>
#include <string.h>

namespace
{
    struct ReleaseReference
    {
            void operator()(REF2* ref) const
            {
                ref_free(ref);
                std::free(ref);
            }
    };

    using Reference = std::unique_ptr<REF2, ReleaseReference>;

    Reference resolve(const char* path) { return Reference(path && *path ? ref_attributes(path) : nullptr); }
}

bool Trick::LegacyStateAccess::exists(const char* path) { return resolve(path) != nullptr; }

Trick::LegacyStateAccess::Status Trick::LegacyStateAccess::assign(const char* path, V_DATA value, const char* units)
{
    auto ref = resolve(path);
    if (!ref || !ref->attr || !ref->address)
    {
        return Status::not_found;
    }
    if (!(ref->attr->io & TRICK_VAR_INPUT))
    {
        return Status::input_denied;
    }
    if (units)
    {
        // ref_free owns the units string along with the parsed address path.
        ref->units = strdup(units);
        if (!ref->units)
        {
            return Status::assignment_failed;
        }
    }

    V_TREE tree {};
    tree.v_data = &value;
    return ref_assignment(ref.get(), &tree) == TRICK_NO_ERROR ? Status::success : Status::assignment_failed;
}
