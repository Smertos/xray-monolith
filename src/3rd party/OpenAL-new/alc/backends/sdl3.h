#ifndef BACKENDS_SDL3_H
#define BACKENDS_SDL3_H

#include "base.h"

struct SDL3BackendFactory final : public BackendFactory {
public:
    bool init() override;

    bool querySupport(BackendType type) override;

    std::string probe(BackendType type) override;

    BackendPtr createBackend(DeviceBase *device, BackendType type) override;

    static BackendFactory &getFactory();
};

#endif /* BACKENDS_SDL3_H */
