#pragma once
#include <cstdint>
#include <mutex>
#include "viper/ViPER.h"

struct Engine {
    std::mutex guard;
    ViPER dsp;
    bool running = false;
};

bool registerControl();
void attachEngine(Engine *);
void detachEngine(Engine *);
