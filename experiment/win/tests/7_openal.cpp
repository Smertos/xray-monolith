#include <AL/al.h>
#include <AL/alc.h>
#include <cstdio>
#include <SDL3/SDL.h>
int main() { ALCdevice* d = alcOpenDevice(nullptr); if (!d) { std::printf("open failed\n"); return 1; } ALCcontext* c = alcCreateContext(d, nullptr); alcMakeContextCurrent(c);
  std::printf("device=%s vendor=%s version=%s sdl_audio=%s\n", alcGetString(d, ALC_DEVICE_SPECIFIER), alGetString(AL_VENDOR), alGetString(AL_VERSION), SDL_GetCurrentAudioDriver());
  static short pcm[4410]; for (int i = 0; i < 4410; ++i) pcm[i] = short((i % 100) * 200); ALuint b, s; alGenBuffers(1, &b); alBufferData(b, AL_FORMAT_MONO16, pcm, sizeof pcm, 44100); alGenSources(1, &s); alSourcei(s, AL_BUFFER, b); alSourcePlay(s); ALint st = AL_PLAYING; int ms = 0; while (st == AL_PLAYING && ms < 5000) { SDL_Delay(20); ms += 20; alGetSourcei(s, AL_SOURCE_STATE, &st); }
  std::printf("played to end=%d after ~%d ms, error=%d\n", st == AL_STOPPED, ms, alGetError()); alcMakeContextCurrent(nullptr); alcDestroyContext(c); alcCloseDevice(d); return st == AL_STOPPED ? 0 : 2; }
