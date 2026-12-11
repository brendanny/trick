#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

// MEMBER FUNCTION:
void Trick::MemoryManager::add_checkpoint_alloc_dependency(const char *name) {
    auto guard = registry->lock();
    if (auto* allocation = registry->named(name))
    {
        dependencies.push_back(allocation);
        stl_dependencies.push_back(allocation);
    }
}

