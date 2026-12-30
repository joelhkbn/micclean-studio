#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mc {

struct WavData {
    int sampleRate = 0;
    int channels = 0;
    std::vector<float> samples; // interleaved, normalized [-1, 1]
};

bool readWavFile(const std::wstring& path, WavData& out, std::string& err);
// bits: 16 = PCM16, 24 = PCM24, 32 = IEEE float32
bool writeWavMono(const std::wstring& path, const float* mono, size_t count, int sampleRate, int bits, std::string& err);
std::vector<float> downmixToMono(const std::vector<float>& interleaved, int channels);

// Streaming mono WAV writer (header sizes patched on close).
class WavWriter {
public:
    ~WavWriter();
    bool open(const std::wstring& path, int sampleRate, int bits, std::string& err);
    bool write(const float* mono, size_t count);
    void close();
    bool isOpen() const { return f_ != nullptr; }
    uint64_t samplesWritten() const { return samples_; }
    const std::wstring& path() const { return path_; }

private:
    bool writeHeader(uint32_t dataSize);

    FILE* f_ = nullptr;
    int sampleRate_ = 48000;
    int bits_ = 24;
    int bytesPerSample_ = 3;
    uint64_t samples_ = 0;
    std::wstring path_;
};

} // namespace mc
