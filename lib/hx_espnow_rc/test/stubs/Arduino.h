#pragma once

//The minimum of Arduino which is needed to compile the statistics on PC

#include <stdint.h>
#include <stddef.h>

unsigned long millis();

class Stream
{
public:
    void print( const char* ) {}
    void printf( const char*, ... ) {}
};
