#ifndef BPF_TYPES_H
#define BPF_TYPES_H

#include <stdint.h>

typedef uint8_t u_char;
typedef uint16_t u_short;
typedef uint32_t u_int;


enum {
    NATIVE_NTOHL = 1,
    NATIVE_NTOHS,
    NATIVE_PRINTF,
    NATIVE_PRINT_STR,
    NATIVE_MAP_LOOKUP,
    NATIVE_MAP_UPDATE,
};





#endif 
