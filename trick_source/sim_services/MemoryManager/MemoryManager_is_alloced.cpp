#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

int Trick::MemoryManager::is_alloced(void* addr)
{
    auto guard = registry->lock();
    return registry->at(addr) != nullptr;
}

int Trick::MemoryManager::var_exists(std::string var_name)
{
    auto guard = registry->lock();
    return registry->named(var_name) != nullptr;
}
