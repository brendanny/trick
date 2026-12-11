#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

namespace Trick
{
    ALLOC_INFO* MemoryManager::get_alloc_info_of(void* addr) { return registry->containing(addr); }

    ALLOC_INFO* MemoryManager::get_alloc_info_at(void* addr) { return registry->at(addr); }

    ALLOC_INFO_MAP_ITER MemoryManager::alloc_info_map_begin() { return registry->addresses().begin(); }
    ALLOC_INFO_MAP_ITER MemoryManager::alloc_info_map_end() { return registry->addresses().end(); }
    VARIABLE_MAP_ITER MemoryManager::variable_map_begin() { return registry->names().begin(); }
    VARIABLE_MAP_ITER MemoryManager::variable_map_end() { return registry->names().end(); }

    std::uint64_t MemoryManager::root_generation(const std::string& name) const
    {
        auto guard         = registry->lock();
        const auto* record = registry->named(name);
        return record ? record->generation : 0;
    }

    int MemoryManager::set_name_at(void* addr, const char* name)
    {
        if (!registry->rename(addr, name))
        {
            emitError("set_name_at() failed. Unknown address, invalid name or duplicate variable name.");
            return -1;
        }
        return 0;
    }
}
