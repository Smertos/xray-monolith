/* Playback through SDL3. Added for xray-monolith; same licence as OpenAL Soft. */

#include "config.h"

#include "sdl3.h"

#include <cstring>
#include <mutex>
#include <string>

#include "almalloc.h"
#include "alnumeric.h"
#include "core/device.h"
#include "core/logging.h"
#include "vector.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>


namespace {

constexpr char defaultDeviceName[] = "Default Device";

/* Calls function(id, name) for each playback device until it returns true. */
template<typename F>
void ForEachDevice(F function)
{
    int count{0};
    SDL_AudioDeviceID *ids{SDL_GetAudioPlaybackDevices(&count)};
    for(int i{0};i < count;++i)
    {
        const char *name{SDL_GetAudioDeviceName(ids[i])};
        if(name && name[0] && function(ids[i], name))
            break;
    }
    SDL_free(ids);
}

struct Sdl3Backend final : public BackendBase {
    Sdl3Backend(DeviceBase *device) noexcept : BackendBase{device}
    { SDL_AddEventWatch(&Sdl3Backend::eventWatchC, this); }
    ~Sdl3Backend() override
    {
        SDL_RemoveEventWatch(&Sdl3Backend::eventWatchC, this);
        close();
    }

    void audioCallback(SDL_AudioStream *stream, int additional) noexcept;
    static void SDLCALL audioCallbackC(void *ptr, SDL_AudioStream *stream, int additional, int) noexcept
    { static_cast<Sdl3Backend*>(ptr)->audioCallback(stream, additional); }

    static bool SDLCALL eventWatchC(void *ptr, SDL_Event *event) noexcept
    {
        if(event->type == SDL_EVENT_AUDIO_DEVICE_REMOVED)
            static_cast<Sdl3Backend*>(ptr)->deviceRemoved(event->adevice.which);
        return true;
    }
    void deviceRemoved(SDL_AudioDeviceID removed) noexcept;

    bool connect(SDL_AudioDeviceID devid) noexcept;
    void close() noexcept;

    void open(const char *name) override;
    bool reset() override;
    void start() override;
    void stop() override;

    /* The device to open, and the logical device that SDL opened for it. */
    SDL_AudioDeviceID mDeviceID{SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK};
    std::mutex mLogicalMutex;
    SDL_AudioDeviceID mLogicalID{0};
    bool mRunning{false};
    SDL_AudioStream *mStream{nullptr};
    SDL_AudioSpec mSpec{};
    al::vector<al::byte> mBuffer;
    uint mFrameSize{0};

    DEF_NEWDEL(Sdl3Backend)
};

void Sdl3Backend::audioCallback(SDL_AudioStream *stream, int additional) noexcept
{
    const uint maxFrames{mDevice->UpdateSize};
    uint frames{(static_cast<uint>(maxi(additional, 0)) + mFrameSize-1) / mFrameSize};
    while(frames > 0)
    {
        const uint todo{minu(frames, maxFrames)};
        mDevice->renderSamples(mBuffer.data(), todo, mDevice->channelsFromFmt());
        SDL_PutAudioStreamData(stream, mBuffer.data(), static_cast<int>(todo * mFrameSize));
        frames -= todo;
    }
}

/* Opens a paused device and lets it play the stream. */
bool Sdl3Backend::connect(SDL_AudioDeviceID devid) noexcept
{
    mLogicalID = SDL_OpenAudioDevice(devid, &mSpec);
    if(!mLogicalID)
        return false;
    SDL_PauseAudioDevice(mLogicalID);
    if(SDL_BindAudioStream(mLogicalID, mStream))
        return true;
    SDL_CloseAudioDevice(mLogicalID);
    mLogicalID = 0;
    return false;
}

void Sdl3Backend::close() noexcept
{
    std::lock_guard<std::mutex> _{mLogicalMutex};
    if(mLogicalID)
        SDL_CloseAudioDevice(mLogicalID);
    mLogicalID = 0;
    SDL_DestroyAudioStream(mStream);
    mStream = nullptr;
}

/* SDL moves a stream of the default device by itself, and sends no event. For a
 * device that was opened by its name, continue on the default device.
 */
void Sdl3Backend::deviceRemoved(SDL_AudioDeviceID removed) noexcept
{
    std::lock_guard<std::mutex> _{mLogicalMutex};
    if(!mLogicalID || removed != mLogicalID)
        return;

    WARN("Playback device \"%s\" was removed\n", mDevice->DeviceName.c_str());
    SDL_CloseAudioDevice(mLogicalID);
    if(!connect(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK))
        mDevice->handleDisconnect("Device removed, no default device: %s", SDL_GetError());
    else if(mRunning)
        SDL_ResumeAudioDevice(mLogicalID);
}

void Sdl3Backend::open(const char *name)
{
    SDL_AudioDeviceID devid{SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK};
    if(name && strcmp(name, defaultDeviceName) != 0)
    {
        bool found{false};
        ForEachDevice([&](SDL_AudioDeviceID id, const char *devname)
        {
            found = strcmp(name, devname) == 0;
            if(found) devid = id;
            return found;
        });
        if(!found)
            throw al::backend_exception{al::backend_error::NoDevice, "Device \"%s\" not found",
                name};
    }

    SDL_AudioSpec spec{};
    int frames{0};
    if(!SDL_GetAudioDeviceFormat(devid, &spec, &frames))
        throw al::backend_exception{al::backend_error::NoDevice, "%s", SDL_GetError()};

    mDeviceID = devid;
    mDevice->DeviceName = name ? name : defaultDeviceName;
}

bool Sdl3Backend::reset()
{
    close();

    /* The device can have changed since open(), if it is the default one. */
    SDL_AudioSpec spec{};
    int frames{0};
    if(!SDL_GetAudioDeviceFormat(mDeviceID, &spec, &frames))
        throw al::backend_exception{al::backend_error::DeviceError, "%s", SDL_GetError()};

    /* SDL converts to the format of the device. Its channel order is the one
     * of Windows for these layouts.
     */
    if(!mDevice->Flags.test(FrequencyRequest))
        mDevice->Frequency = static_cast<uint>(spec.freq);
    if(!mDevice->Flags.test(ChannelsRequest))
    {
        switch(spec.channels)
        {
        case 1: mDevice->FmtChans = DevFmtMono; break;
        case 4: mDevice->FmtChans = DevFmtQuad; break;
        case 6: mDevice->FmtChans = DevFmtX51; break;
        case 7: mDevice->FmtChans = DevFmtX61; break;
        case 8: mDevice->FmtChans = DevFmtX71; break;
        default: mDevice->FmtChans = DevFmtStereo; break;
        }
    }
    switch(mDevice->FmtChans)
    {
    case DevFmtMono: spec.channels = 1; break;
    case DevFmtQuad: spec.channels = 4; break;
    case DevFmtX51: spec.channels = 6; break;
    case DevFmtX61: spec.channels = 7; break;
    case DevFmtX71: spec.channels = 8; break;
    default:
        mDevice->FmtChans = DevFmtStereo;
        spec.channels = 2;
        break;
    }
    mDevice->FmtType = DevFmtFloat;
    spec.format = SDL_AUDIO_F32;
    spec.freq = static_cast<int>(mDevice->Frequency);

    if(frames > 0)
        mDevice->UpdateSize = static_cast<uint>(frames);
    mDevice->BufferSize = mDevice->UpdateSize * 2;
    setDefaultWFXChannelOrder();

    mFrameSize = mDevice->frameSizeFromFmt();
    mBuffer.resize(size_t{mDevice->UpdateSize} * mFrameSize);

    std::lock_guard<std::mutex> _{mLogicalMutex};
    mSpec = spec;
    mStream = SDL_CreateAudioStream(&spec, &spec);
    if(!mStream || !SDL_SetAudioStreamGetCallback(mStream, &Sdl3Backend::audioCallbackC, this)
        || !connect(mDeviceID))
        throw al::backend_exception{al::backend_error::DeviceError, "%s", SDL_GetError()};
    return true;
}

void Sdl3Backend::start()
{
    std::lock_guard<std::mutex> _{mLogicalMutex};
    if(!SDL_ResumeAudioDevice(mLogicalID))
        throw al::backend_exception{al::backend_error::DeviceError, "%s", SDL_GetError()};
    mRunning = true;
}

void Sdl3Backend::stop()
{
    std::lock_guard<std::mutex> _{mLogicalMutex};
    mRunning = false;
    SDL_PauseAudioDevice(mLogicalID);
    /* Wait for a callback that already runs. */
    SDL_LockAudioStream(mStream);
    SDL_UnlockAudioStream(mStream);
}

} // namespace

BackendFactory &SDL3BackendFactory::getFactory()
{
    static SDL3BackendFactory factory{};
    return factory;
}

bool SDL3BackendFactory::init()
{ return SDL_InitSubSystem(SDL_INIT_AUDIO); }

bool SDL3BackendFactory::querySupport(BackendType type)
{ return type == BackendType::Playback; }

std::string SDL3BackendFactory::probe(BackendType type)
{
    std::string outnames;
    if(type != BackendType::Playback)
        return outnames;

    /* Includes null char. */
    outnames.append(defaultDeviceName, sizeof(defaultDeviceName));
    ForEachDevice([&](SDL_AudioDeviceID, const char *name)
    {
        outnames.append(name, strlen(name)+1);
        return false;
    });
    return outnames;
}

BackendPtr SDL3BackendFactory::createBackend(DeviceBase *device, BackendType type)
{
    if(type == BackendType::Playback)
        return BackendPtr{new Sdl3Backend{device}};
    return nullptr;
}
