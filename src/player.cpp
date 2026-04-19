#include "player.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>

Player::~Player() { stop(); }

bool Player::play(const std::string& url) {
    stop();
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        execlp("ffplay", "ffplay",
               "-autoexit",
               "-loglevel", "warning",
               "-window_title", "m3u_player",
               url.c_str(),
               (char*)nullptr);
        std::fprintf(stderr, "ffplay not found on PATH\n");
        _exit(127);
    }
    pid_ = pid;
    return true;
}

void Player::stop() {
    if (pid_ <= 0) return;
    kill(pid_, SIGTERM);
    int status = 0;
    waitpid(pid_, &status, 0);
    pid_ = -1;
}

bool Player::running() {
    if (pid_ <= 0) return false;
    int status = 0;
    pid_t r = waitpid(pid_, &status, WNOHANG);
    if (r == 0) return true;
    pid_ = -1;
    return false;
}
