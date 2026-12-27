// The game must start and keep running without a sound device, and must use a
// device that appears later. OpenAL Soft runs with its driver "null", and the
// functions below decide which devices are plugged in.
#include "StdAfx.h"

#include "../../src/xrSound/SoundRender_CoreA.h"

#include <AL/alext.h>
#include <dlfcn.h>
#include <vorbis/vorbisenc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern int psSoundTargets;
extern int psSoundCacheSizeMB;

namespace sound_device_tests
{
bool simulated = false;
bool busy = false; // Another program uses the devices.
std::vector<std::string> plugged;
std::map<ALCdevice*, std::string> opened;

template <typename Function>
Function original(const char* name)
{
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

bool is_plugged(const std::string& name)
{
    return std::find(plugged.begin(), plugged.end(), name) != plugged.end();
}
} // namespace sound_device_tests

// These hide the functions of the OpenAL library.
extern "C" ALCdevice* alcOpenDevice(const ALCchar* name)
{
    using namespace sound_device_tests;
    static const auto open = original<LPALCOPENDEVICE>("alcOpenDevice");
    if (!simulated)
        return open(name);
    if (busy || !name || !is_plugged(name))
        return nullptr;
    ALCdevice* device = open(nullptr);
    opened[device] = name;
    return device;
}

extern "C" ALCboolean alcCloseDevice(ALCdevice* device)
{
    static const auto close = sound_device_tests::original<LPALCCLOSEDEVICE>("alcCloseDevice");
    sound_device_tests::opened.erase(device);
    return close(device);
}

extern "C" const ALCchar* alcGetString(ALCdevice* device, ALCenum parameter)
{
    using namespace sound_device_tests;
    static const auto get = original<LPALCGETSTRING>("alcGetString");
    static std::string names;
    if (!simulated || device)
        return get(device, parameter);
    if (parameter == ALC_DEFAULT_DEVICE_SPECIFIER)
        return plugged.empty() ? nullptr : plugged[0].c_str();
    if (parameter != ALC_ALL_DEVICES_SPECIFIER)
        return get(device, parameter);
    names.clear();
    for (const std::string& name : plugged)
        names.append(name).push_back('\0');
    return names.c_str();
}

extern "C" void alcGetIntegerv(ALCdevice* device, ALCenum parameter, ALCsizei size, ALCint* values)
{
    using namespace sound_device_tests;
    static const auto get = original<LPALCGETINTEGERV>("alcGetIntegerv");
    get(device, parameter, size, values);
    const auto entry = opened.find(device);
    if (parameter == ALC_CONNECTED && entry != opened.end())
        *values = is_plugged(entry->second);
}

namespace sound_device_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// Half a second of a tone
void write_tone(const char* path)
{
    FILE* file = std::fopen(path, "wb");
    require(file != nullptr, "cannot write the sound");
    vorbis_info info;
    vorbis_comment comment;
    vorbis_dsp_state state;
    vorbis_block block;
    ogg_stream_state stream;
    ogg_page page;
    ogg_packet packet, comment_packet, code_packet;
    vorbis_info_init(&info);
    require(vorbis_encode_init_vbr(&info, 1, 44100, 0.1f) == 0, "cannot encode the sound");
    vorbis_comment_init(&comment);
    vorbis_analysis_init(&state, &info);
    vorbis_block_init(&state, &block);
    ogg_stream_init(&stream, 1);
    const auto write_page = [&] {
        std::fwrite(page.header, 1, page.header_len, file);
        std::fwrite(page.body, 1, page.body_len, file);
    };

    vorbis_analysis_headerout(&state, &comment, &packet, &comment_packet, &code_packet);
    ogg_stream_packetin(&stream, &packet);
    ogg_stream_packetin(&stream, &comment_packet);
    ogg_stream_packetin(&stream, &code_packet);
    while (ogg_stream_flush(&stream, &page))
        write_page();

    constexpr int count = 22050;
    float** samples = vorbis_analysis_buffer(&state, count);
    for (int index = 0; index != count; ++index)
        samples[0][index] = 0.2f * sinf(index * 0.06f);
    vorbis_analysis_wrote(&state, count);
    vorbis_analysis_wrote(&state, 0);
    while (vorbis_analysis_blockout(&state, &block) == 1)
    {
        vorbis_analysis(&block, nullptr);
        vorbis_bitrate_addblock(&block);
        while (vorbis_bitrate_flushpacket(&state, &packet))
        {
            ogg_stream_packetin(&stream, &packet);
            while (ogg_stream_pageout(&stream, &page))
                write_page();
        }
    }
    while (ogg_stream_flush(&stream, &page))
        write_page();

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&state);
    vorbis_comment_clear(&comment);
    vorbis_info_clear(&info);
    std::fclose(file);
}

int heard = 0;

void __stdcall on_sound(ref_sound_data_ptr, float)
{
    ++heard;
}

void frame()
{
    ::Sound->update(Fvector().set(0, 0, 0), Fvector().set(0, 0, 1), Fvector().set(0, 1, 0));
    Sleep(10);
}

template <typename Condition>
bool wait_for(Condition condition, float seconds)
{
    CTimer timer;
    timer.Start();
    while (!condition() && timer.GetElapsed_sec() < seconds)
        frame();
    return condition();
}

// Empty for the silent device
std::string current_device()
{
    const auto entry = opened.find(alcGetContextsDevice(alcGetCurrentContext()));
    return entry == opened.end() ? std::string() : entry->second;
}

bool uses(const char* name)
{
    return !SoundRenderA->is_silent() && current_device() == name;
}

int rendered_sounds()
{
    CSound_stats stats;
    ::Sound->statistic(&stats, nullptr);
    return stats._rendered;
}

int log_lines(const char* text)
{
    int count = 0;
    xr_string line;
    for (int index = 0; index != int(LogLineCount()); ++index)
        count += LogLine(index, line) && strstr(line.c_str(), text);
    return count;
}

// Sounds end in time and the AI hears them, with any device and with none.
void play_a_sound(ref_sound& tone)
{
    heard = 0;
    // The sound system passes the object on, but does not use it.
    tone.play(reinterpret_cast<CObject*>(&heard));
    require(wait_for([&] { return rendered_sounds() == 1; }, 1.f), "a sound did not start");
    require(wait_for([&] { return !tone._feedback(); }, 2.f), "a sound did not end");
    require(heard > 0, "the AI did not hear a sound");
}
} // namespace sound_device_tests

// SoundDeviceTests            devices come and go
// SoundDeviceTests no-driver  OpenAL Soft itself finds no driver
int SoundDeviceTests(int argument_count, char** arguments)
{
    using namespace sound_device_tests;
    simulated = argument_count < 2 || std::strcmp(arguments[1], "no-driver") != 0;
    setenv("ALSOFT_DRIVERS", simulated ? "null" : "none", 1);

    Core._initialize("sound_device", nullptr, FALSE);
    // The two tests may run at the same time.
    const std::string name = simulated ? "sound_device_tone" : "sound_no_driver_tone";
    write_tone(("./" + name + ".ogg").c_str());
    FS.append_path("$game_sounds$", "./", nullptr, FALSE);
    FS.append_path("$game_data$", "./sound_device_data/", nullptr, FALSE);
    FS.append_path("$level$", "./sound_device_level/", nullptr, FALSE);
    psSoundTargets = 8;
    psSoundCacheSizeMB = 16;

    CSound_manager_interface::_create(0);
    CSound_manager_interface::_create(1);
    ::Sound->set_handler(on_sound);
    require(SoundRenderA->is_silent() && ::Sound->is_ready(), "the game did not start without a device");
    ref_sound tone;
    tone.create(name.c_str(), st_Effect, 1);
    play_a_sound(tone);
    require(log_lines("! SOUND: No usable sound device") == 1, "the log does not name the problem once");

    if (simulated)
    {
        plugged = {"First"};
        require(wait_for([] { return uses("First"); }, 4.f), "a new device was not used");
        play_a_sound(tone);

        tone.play(nullptr, sm_Looped);
        require(wait_for([] { return rendered_sounds() == 1; }, 1.f), "a looped sound did not start");
        plugged = {"First", "Second"};
        wait_for([] { return false; }, 0.1f);
        plugged = {"Second"};
        require(wait_for([] { return uses("Second"); }, 4.f), "the remaining device was not used");
        frame();
        require(tone._feedback() && rendered_sounds() == 1, "a sound did not continue on the remaining device");

        plugged.clear();
        // A sound that starts again while the device changes
        tone.play(nullptr, sm_Looped);
        SoundRenderA->bPendingDeviceListRefresh = TRUE;
        frame();
        require(SoundRenderA->is_silent(), "the last device was removed, but is still in use");
        frame();
        require(tone._feedback() && rendered_sounds() == 1, "a sound did not continue without a device");

        busy = true;
        plugged = {"Second"};
        wait_for([] { return !SoundRenderA->is_silent(); }, 2.5f);
        require(SoundRenderA->is_silent(), "a busy device is in use");
        busy = false;
        ::Sound->_restart(); // snd_restart
        frame();
        require(uses("Second"), "snd_restart did not use the device");
        tone.stop();
        play_a_sound(tone);
    }

    tone.destroy();
    CSound_manager_interface::_destroy();
    std::puts("sound device: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
