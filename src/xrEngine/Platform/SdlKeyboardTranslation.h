#pragma once

#ifndef XR_MODULES
#include "../../xrInputContract/InputEvent.h"
#endif

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>

#include <cstddef>
#include <optional>

namespace xray
{
namespace platform
{
namespace detail
{
input::PhysicalKey translate_sdl_scancode(SDL_Scancode scancode);
std::optional<input::InputEvent> convert_sdl_keyboard_event(SDL_KeyboardEvent const& event);
bool stable_sdl_key_name(input::LegacyKeyCode legacy_code, char* destination, std::size_t destination_size);
} // namespace detail
} // namespace platform
} // namespace xray
