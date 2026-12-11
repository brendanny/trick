#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

#include <algorithm>
#include <dlfcn.h>
#include <iostream>
#include <sstream>
#include <stdlib.h>

// MEMBER FUNCTION
int Trick::MemoryManager::delete_var(void* address ) {

    if (address == 0) {
        if (debug_level) {
            std::stringstream message;
            message << "Cannot delete memory at NULL.";
            emitWarning(message.str());
        }
        return 1;
    }

    auto allocation = registry->detach(address);
    if (allocation)
    {
        release_allocation(allocation.get());
    }
    else
    {
        // The allocation (address) we're tring to delete may have just been
	// deleted by a user's destructor (using delete_var). Check the deleted_addr_list
	// to see if the allocation was just deleted. If it was, then there's no
	// problem. If it wasn't, then the MemoryManager never knew about it, and
	// this call to delete_var() is a problem.

	if ( resetting_memory == true) {
            // Check the deleted_addr_list to see whether we recently deleted this address.
	    std::list<void*>::iterator iter =
	        std::find( deleted_addr_list.begin(), deleted_addr_list.end(), address );
	    // If we didn't recently delete it, then there's a problem.
	    if ( iter == deleted_addr_list.end() ) {
                std::stringstream message;
                message << "The MemoryManager cannot delete memory at address ["
                        << address << "] because it has no record of it. Furthermore,"
			<< " the MemoryManager has not recently deleted it while"
			<< " resetting memory for a checkpoint reload.";
                emitWarning(message.str());
	    }
	} else {
            std::stringstream message;
            message << "The MemoryManager cannot delete memory at address ["
                    << address << "] because it has no record of it.";
            emitWarning(message.str());
	}

        return 1 ;
    }

    return 0;
}

// Both indexes must be detached before invoking a potentially reentrant destructor.
void Trick::MemoryManager::release_allocation(ALLOC_INFO* allocation)
{
    if (allocation->stcl == TRICK_LOCAL)
    {
        auto* base = static_cast<char*>(allocation->start) - allocation->sentinel_bytes;
        if (resetting_memory)
        {
            deleted_addr_list.push_back(base);
        }
        if (allocation->alloc_type == TRICK_ALLOC_MALLOC)
        {
            io_src_destruct_class(allocation);
            free(base);
        }
        else if (allocation->alloc_type == TRICK_ALLOC_NEW)
        {
            io_src_delete_class(allocation);
        }
    }
    if (debug_level)
    {
        std::cout << "Deleted allocation at address " << allocation->start << "." << std::endl;
    }
}

int Trick::MemoryManager::delete_var(std::string name)
{
    auto allocation = registry->detach(name);
    if (!allocation)
    {
        emitError("Cannot delete variable \"" + name + "\" because it doesn't exist.");
        return 1;
    }
    release_allocation(allocation.get());
    return 0;
}

// MEMBER FUNCTION
int Trick::MemoryManager::delete_extern_var( void* address) {
    // delete_var will remove the external variable from the allocation map
    return delete_var(address) ;
}

// MEMBER FUNCTION
int Trick::MemoryManager::delete_extern_var( std::string name) {
    // delete_var will remove the external variable from the allocation map
    return delete_var(name) ;
}

