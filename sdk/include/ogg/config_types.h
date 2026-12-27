#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__

/* libogg generates this file at configure time. os_types.h uses it only on
   platforms that it does not list, such as Linux. */

#include <stdint.h>

typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;

#endif
