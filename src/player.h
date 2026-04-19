#pragma once

#include <string>
#include <sys/types.h>

class Player {
public:
    ~Player();

    bool play(const std::string& url);
    void stop();
    bool running();

private:
    pid_t pid_ = -1;
};
