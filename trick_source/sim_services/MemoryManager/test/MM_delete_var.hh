/*
PURPOSE: (Testing)
*/
#include "trick/mm_macros.hh"

#include <stddef.h>

class CountMe {
public:
    int a;
    static size_t count;
     CountMe() { count ++; }
    ~CountMe() { count --; }
} ;

class TrackedElement
{
        TRICK_MM_INTERFACE(TrackedElement, TrackedElement)
    public:
        TrackedElement()
            : value(17)
        {
        }
        int value;
};
