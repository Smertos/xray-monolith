#pragma once

// The linker sends the startup code here instead of to the engine's main().
extern "C" int __wrap_main(int argument_count, char** arguments);
#define main __wrap_main
