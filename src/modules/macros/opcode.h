#pragma once
// Macros that a module cannot export. Generated from the headers that define them.
#define MATRIX4X4_EPSILON (1.0e-7f)
#define IEEE_MAX_FLOAT 0x7f7fffff
#define INV3 0.33333333333333333333f
#define INVALID_ID 0xffffffff
#define CONTAINER_STATS 
#define AND &
#define Alignment 
#define CHECKALLOC(x) if(!x) return false;
#define OPC_TRITRI_EPSILON_TEST 
#define GREATER(x,y) AIR(x) > IR(y)
#define AIR(x) (IR(x)&0x7fffffff)
#define SIZEOFOBJECT sizeof(*this)
#define OPC_CPU_COMPARE 
#define OPCODE_API 
#define MESHMERIZER_API OPCODE_API
#define ICEMATHS_API OPCODE_API
#define SIGN_BITMASK 0x80000000
#define IS_NEGATIVE_FLOAT(x) (IR(x)&0x80000000)
#define FR(x) ((float&)(x))
#define ASSERT assert
#define SetIceError false
#define EC_OUTOFMEMORY "Out of memory"
#define ICECORE_API OPCODE_API
#define FUNCTION extern "C"
#define IEEE_1_0 0x3f800000
#define inline_ inline
#define IR(x) ((udword&)(x))
