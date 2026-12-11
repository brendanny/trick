#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

#include "trick/ClassicCheckPointAgent.hh"

#include <dlfcn.h>
#include <stdlib.h>
#include <sys/mman.h>
// Global pointer to the (singleton) MemoryManager for the C language interface.
Trick::MemoryManager * trick_MM = NULL;

// CLASS VARIABLE INITIALIZATION
int Trick::MemoryManager::instance_count = 0;
bool Trick::MemoryManager::restore_stls_default = true;

// CONSTRUCTOR
Trick::MemoryManager::MemoryManager()
    : registry(new StateRegistry)
{


    // The MemoryManager is a singleton. That is only one instance of it is allowed.
    if (instance_count != 0) {
        throw std::logic_error("Only one instance of the Memory Manager is allowed.");
    }
    instance_count ++;

    debug_level = 0;
    hexfloat_checkpoint = 0;
    hexfloat_decimal_comment_checkpoint = false;
    reduced_checkpoint  = 1;
    resetting_memory = false;
    expanded_arrays  = 0;
    checkpoint_restore_success = true;
    checkpoint_write_success            = true;
    checkpoint_write_pid                = -1;
    checkpoint_write_shared             = nullptr;

    pthread_mutex_init(&checkpoint_write_mutex, nullptr);

    defaultCheckPointAgent = new ClassicCheckPointAgent( this);
    defaultCheckPointAgent->set_reduced_checkpoint( reduced_checkpoint);
    defaultCheckPointAgent->set_hexfloat_checkpoint( hexfloat_checkpoint);
    defaultCheckPointAgent->set_hexfloat_decimal_comment_checkpoint( hexfloat_decimal_comment_checkpoint);
    defaultCheckPointAgent->set_debug_level( debug_level);

    currentCheckPointAgent = defaultCheckPointAgent;

    dlhandles.push_back(dlopen( NULL, RTLD_LAZY)) ;

    local_anon_var_prefix = "trick_anon_local_";
    extern_anon_var_prefix = "trick_anon_extern_";

    primitive_types.insert(std::string("char")) ;
    primitive_types.insert(std::string("unsigned char")) ;
    primitive_types.insert(std::string("short")) ;
    primitive_types.insert(std::string("unsigned short")) ;
    primitive_types.insert(std::string("int")) ;
    primitive_types.insert(std::string("unsigned int")) ;
    primitive_types.insert(std::string("long")) ;
    primitive_types.insert(std::string("unsigned long")) ;
    primitive_types.insert(std::string("long long")) ;
    primitive_types.insert(std::string("unsigned long long")) ;
    primitive_types.insert(std::string("double")) ;
    primitive_types.insert(std::string("float")) ;
    primitive_types.insert(std::string("bool")) ;
    // add stdint.h types
    primitive_types.insert(std::string("int8_t")) ;
    primitive_types.insert(std::string("uint8_t")) ;
    primitive_types.insert(std::string("int16_t")) ;
    primitive_types.insert(std::string("uint16_t")) ;
    primitive_types.insert(std::string("int32_t")) ;
    primitive_types.insert(std::string("uint32_t")) ;
    primitive_types.insert(std::string("int64_t")) ;
    primitive_types.insert(std::string("uint64_t")) ;

    trick_MM = this;
    return ;
}

Trick::MemoryManager::~MemoryManager()
{
    // Let a forked checkpoint writer finish and collect it before tearing down. No other
    // thread may still be using the MemoryManager (e.g. waiting on that writer) at this point.
    wait_for_checkpoint_write();

    if (instance_count > 0) {
        instance_count --;
    }

    delete defaultCheckPointAgent ;

    if (checkpoint_write_shared != nullptr)
    {
        munmap(checkpoint_write_shared, sizeof(*checkpoint_write_shared));
        checkpoint_write_shared = nullptr;
    }

    // Remove each binding before any user delete operator can re-enter the manager.
    while (!registry->addresses().empty())
    {
        auto allocation = registry->detach(registry->addresses().begin()->first);
        if (allocation->stcl == TRICK_LOCAL)
        {
            if (allocation->alloc_type == TRICK_ALLOC_MALLOC)
            {
                free(static_cast<char*>(allocation->start) - allocation->sentinel_bytes);
            }
            else if (allocation->alloc_type == TRICK_ALLOC_NEW)
            {
                io_src_delete_class(allocation.get());
            }
        }
    }
    trick_MM = nullptr;

    pthread_mutex_destroy(&checkpoint_write_mutex);
}

#include <sstream>
void Trick::MemoryManager::emitMessage( std::string message) {
    std::cerr << "MemoryManager:" << message << std::endl;
    std::cerr.flush();
}

void Trick::MemoryManager::emitError( std::string message) {
    std::stringstream ss;
    ss << "ERROR:" << message << std::endl;
    emitMessage( ss.str() );
}

void Trick::MemoryManager::emitWarning( std::string message) {
    std::stringstream ss;
    ss << "WARNING:" << message << std::endl;
    emitMessage( ss.str() );
}

