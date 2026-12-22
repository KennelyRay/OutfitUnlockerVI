// Frame timing of the mod's own work, to find what makes the game stutter. Each named step adds its time to the frame;
// endFrame() logs the frame when the mod spent more than kSlowMs in it (at most one line every 2 s), naming the steps.
#pragma once

namespace wu::perf {

constexpr double kSlowMs = 8.0;

class Timer {
public:
    explicit Timer(const char* step);
    ~Timer();  // adds the time since construction to STEP
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

private:
    const char* step_;
    long long t0_;
};

void add(const char* step, double ms);
void endFrame(const char* where);  // script thread, once a frame
void summary(const char* where);   // logs the worst frame since the last summary, and resets it

}  // namespace wu::perf
