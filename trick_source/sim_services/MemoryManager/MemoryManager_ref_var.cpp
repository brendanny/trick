#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

#include "trick/value.h"
#include "trick/vval.h"

#include <stdio.h>
#include <string.h>

int Trick::MemoryManager::ref_var( REF2* R,
                                   char* name) {
    ALLOC_INFO* alloc_info;

    auto guard = registry->lock();
    alloc_info = registry->named(name);
    if (alloc_info)
    {
        R->attr = make_reference_attr( alloc_info);
        R->ref_attr = R->attr;
        R->address = alloc_info->start;

        if ( R->create_add_path ) {
            ADDRESS_NODE * address_node ;

            address_node = new ADDRESS_NODE ;
            address_node->operator_ = AO_ADDRESS ;
            address_node->operand.address = R->address ;
            DLL_AddTail(address_node , R->address_path) ;
        }

        return (MM_OK);
    }
    return (MM_UNDEFINED_REFERENCE);
}
