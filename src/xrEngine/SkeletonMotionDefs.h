#ifndef skeleton_motion_defs_inluded
#define skeleton_motion_defs_inluded

#pragma once

inline const u32 MAX_PARTS = 4;

inline const f32 SAMPLE_FPS = 30.f;
inline const f32 SAMPLE_SPF = (1.f / SAMPLE_FPS);
inline f32 const END_EPS = SAMPLE_SPF + EPS;
inline const f32 KEY_Quant = 32767.f;
inline const f32 KEY_QuantI = 1.f / KEY_Quant;

#endif
