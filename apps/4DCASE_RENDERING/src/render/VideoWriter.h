// MP4 (H.264) writer on Windows Media Foundation (no ffmpeg needed).
#pragma once
#include <string>
#include <cstdint>

namespace cr {
class VideoWriter {
public:
    ~VideoWriter() { close(); }
    bool open(const std::string& path, int w, int h, int fps, int bitrateMbps, std::string& err);
    bool addFrame(const uint8_t* rgba, std::string& err);   // top-down RGBA8, w*h*4
    bool close();
    bool isOpen() const { return writer_ != nullptr; }
private:
    void* writer_ = nullptr;
    unsigned long stream_ = 0;
    int w_ = 0, h_ = 0, fps_ = 30;
    long long frame_ = 0;
    bool mfStarted_ = false;
};
}
