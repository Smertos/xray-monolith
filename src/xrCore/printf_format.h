#pragma once

// Marks a function that takes a printf format, so that the compiler compares the
// arguments with it. The numbers are the positions of the format and of the first
// argument. In a member function, "this" is number 1.
#if defined(__GNUC__) || defined(__clang__)
#define XR_PRINTF_FORMAT(string, first) __attribute__((__format__(__printf__, string, first)))
#else
#define XR_PRINTF_FORMAT(string, first)
#endif
