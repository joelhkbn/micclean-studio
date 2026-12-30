#include "io/wav.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace mc {

static uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
static void wr16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); }
static void wr32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); v.push_back((x >> 16) & 0xFF); v.push_back((x >> 24) & 0xFF);
}

bool readWavFile(const std::wstring& path, WavData& out, std::string& err) {
    out = WavData{};
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { err = "cannot open file for reading"; return false; }
    fseek(f, 0, SEEK_END);
    long long fsize = _ftelli64(f);
    fseek(f, 0, SEEK_SET);
    if (fsize < 44) { fclose(f); err = "file too small to be WAV"; return false; }
    std::vector<uint8_t> buf(static_cast<size_t>(fsize));
    if (fread(buf.data(), 1, buf.size(), f) != buf.size()) { fclose(f); err = "read failed"; return false; }
    fclose(f);

    if (memcmp(buf.data(), "RIFF", 4) != 0 || memcmp(buf.data() + 8, "WAVE", 4) != 0) {
        err = "not a RIFF/WAVE file";
        return false;
    }
    uint16_t formatTag = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t sampleRate = 0;
    bool haveFmt = false;
    size_t dataOffset = 0, dataSize = 0;
    bool haveData = false;

    size_t pos = 12;
    while (pos + 8 <= buf.size()) {
        const uint8_t* p = buf.data() + pos;
        uint32_t chunkSize = rd32(p + 4);
        size_t body = pos + 8;
        if (body + chunkSize > buf.size()) chunkSize = static_cast<uint32_t>(buf.size() - body);
        if (memcmp(p, "fmt ", 4) == 0 && chunkSize >= 16) {
            formatTag = rd16(buf.data() + body);
            channels = rd16(buf.data() + body + 2);
            sampleRate = rd32(buf.data() + body + 4);
            blockAlign = rd16(buf.data() + body + 12);
            bits = rd16(buf.data() + body + 14);
            if (formatTag == 0xFFFE && chunkSize >= 40) {
                formatTag = rd16(buf.data() + body + 24); // subformat GUID first 2 bytes
            }
            haveFmt = true;
        } else if (memcmp(p, "data", 4) == 0) {
            dataOffset = body;
            dataSize = chunkSize;
            haveData = true;
        }
        pos = body + chunkSize + (chunkSize & 1);
    }
    if (!haveFmt || !haveData) { err = "missing fmt or data chunk"; return false; }
    if (channels == 0 || sampleRate == 0) { err = "invalid WAV header"; return false; }
    bool isFloat = formatTag == 3;
    bool isPcm = formatTag == 1;
    if (!isFloat && !isPcm) { err = "unsupported WAV format tag"; return false; }
    if (isPcm && bits != 8 && bits != 16 && bits != 24 && bits != 32) { err = "unsupported PCM bit depth"; return false; }
    if (isFloat && bits != 32 && bits != 64) { err = "unsupported float bit depth"; return false; }
    int bytesPerSample = bits / 8;
    if (bytesPerSample <= 0) { err = "invalid bit depth"; return false; }
    size_t frameBytes = static_cast<size_t>(bytesPerSample) * channels;
    if (frameBytes == 0) { err = "invalid frame size"; return false; }
    size_t frames = dataSize / frameBytes;
    out.sampleRate = static_cast<int>(sampleRate);
    out.channels = channels;
    out.samples.resize(frames * channels);

    const uint8_t* d = buf.data() + dataOffset;
    for (size_t i = 0; i < frames * channels; ++i) {
        const uint8_t* s = d + i * bytesPerSample;
        float v = 0.0f;
        if (isFloat) {
            if (bits == 32) {
                float fv;
                memcpy(&fv, s, 4);
                v = fv;
            } else {
                double dv;
                memcpy(&dv, s, 8);
                v = static_cast<float>(dv);
            }
        } else if (bits == 8) {
            v = (static_cast<float>(s[0]) - 128.0f) / 128.0f;
        } else if (bits == 16) {
            int16_t iv = static_cast<int16_t>(rd16(s));
            v = static_cast<float>(iv) / 32768.0f;
        } else if (bits == 24) {
            int32_t iv = static_cast<int32_t>(s[0] | (s[1] << 8) | (s[2] << 16));
            if (iv & 0x800000) iv |= ~0xFFFFFF;
            v = static_cast<float>(iv) / 8388608.0f;
        } else if (bits == 32) {
            int32_t iv = static_cast<int32_t>(rd32(s));
            v = static_cast<float>(static_cast<double>(iv) / 2147483648.0);
        }
        out.samples[i] = v;
    }
    return true;
}

bool writeWavMono(const std::wstring& path, const float* mono, size_t count, int sampleRate, int bits, std::string& err) {
    bool isFloat = bits == 32;
    int bytesPerSample = isFloat ? 4 : bits / 8;
    if (!isFloat && bits != 16 && bits != 24) { err = "unsupported output bit depth"; return false; }
    uint32_t dataSize = static_cast<uint32_t>(count * bytesPerSample);
    std::vector<uint8_t> hdr;
    hdr.reserve(64);
    hdr.insert(hdr.end(), {'R', 'I', 'F', 'F'});
    wr32(hdr, 36 + 18 + dataSize);
    hdr.insert(hdr.end(), {'W', 'A', 'V', 'E'});
    hdr.insert(hdr.end(), {'f', 'm', 't', ' '});
    wr32(hdr, isFloat ? 18 : 16);
    wr16(hdr, isFloat ? 3 : 1);
    wr16(hdr, 1);
    wr32(hdr, static_cast<uint32_t>(sampleRate));
    wr32(hdr, static_cast<uint32_t>(sampleRate * bytesPerSample));
    wr16(hdr, static_cast<uint16_t>(bytesPerSample));
    wr16(hdr, static_cast<uint16_t>(bits));
    if (isFloat) wr16(hdr, 0);
    hdr.insert(hdr.end(), {'d', 'a', 't', 'a'});
    wr32(hdr, dataSize);

    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) { err = "cannot open file for writing"; return false; }
    bool ok = fwrite(hdr.data(), 1, hdr.size(), f) == hdr.size();
    if (ok) {
        std::vector<uint8_t> block;
        block.resize(4096 * bytesPerSample);
        size_t i = 0;
        while (i < count && ok) {
            size_t n = std::min<size_t>(4096, count - i);
            for (size_t j = 0; j < n; ++j) {
                float x = mono[i + j];
                if (x > 1.0f) x = 1.0f;
                if (x < -1.0f) x = -1.0f;
                uint8_t* p = block.data() + j * bytesPerSample;
                if (isFloat) {
                    memcpy(p, &x, 4);
                } else if (bits == 16) {
                    int32_t v = static_cast<int32_t>(std::lrint(x * 32767.0f));
                    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF;
                } else {
                    int32_t v = static_cast<int32_t>(std::lrint(static_cast<double>(x) * 8388607.0));
                    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF;
                }
            }
            ok = fwrite(block.data(), bytesPerSample, n, f) == n;
            i += n;
        }
    }
    fclose(f);
    if (!ok) err = "write failed";
    return ok;
}

std::vector<float> downmixToMono(const std::vector<float>& interleaved, int channels) {
    if (channels <= 1) return interleaved;
    size_t frames = interleaved.size() / static_cast<size_t>(channels);
    std::vector<float> mono(frames, 0.0f);
    float inv = 1.0f / static_cast<float>(channels);
    for (size_t i = 0; i < frames; ++i) {
        float s = 0.0f;
        for (int c = 0; c < channels; ++c) s += interleaved[i * channels + c];
        mono[i] = s * inv;
    }
    return mono;
}

WavWriter::~WavWriter() { close(); }

bool WavWriter::writeHeader(uint32_t dataSize) {
    bool isFloat = bits_ == 32;
    std::vector<uint8_t> hdr;
    hdr.reserve(64);
    hdr.insert(hdr.end(), {'R', 'I', 'F', 'F'});
    wr32(hdr, 36 + 18 + dataSize);
    hdr.insert(hdr.end(), {'W', 'A', 'V', 'E'});
    hdr.insert(hdr.end(), {'f', 'm', 't', ' '});
    wr32(hdr, isFloat ? 18 : 16);
    wr16(hdr, isFloat ? 3 : 1);
    wr16(hdr, 1);
    wr32(hdr, static_cast<uint32_t>(sampleRate_));
    wr32(hdr, static_cast<uint32_t>(sampleRate_ * bytesPerSample_));
    wr16(hdr, static_cast<uint16_t>(bytesPerSample_));
    wr16(hdr, static_cast<uint16_t>(bits_));
    if (isFloat) wr16(hdr, 0);
    hdr.insert(hdr.end(), {'d', 'a', 't', 'a'});
    wr32(hdr, dataSize);
    fseek(f_, 0, SEEK_SET);
    return fwrite(hdr.data(), 1, hdr.size(), f_) == hdr.size();
}

bool WavWriter::open(const std::wstring& path, int sampleRate, int bits, std::string& err) {
    close();
    if (bits != 16 && bits != 24 && bits != 32) { err = "unsupported bit depth"; return false; }
    path_ = path;
    sampleRate_ = sampleRate;
    bits_ = bits;
    bytesPerSample_ = bits / 8;
    samples_ = 0;
    f_ = _wfopen(path.c_str(), L"wb");
    if (!f_) { err = "cannot open recording file"; return false; }
    if (!writeHeader(0)) { close(); err = "cannot write WAV header"; return false; }
    return true;
}

bool WavWriter::write(const float* mono, size_t count) {
    if (!f_ || count == 0) return true;
    std::vector<uint8_t> block(count * bytesPerSample_);
    bool isFloat = bits_ == 32;
    for (size_t i = 0; i < count; ++i) {
        float x = mono[i];
        if (x > 1.0f) x = 1.0f;
        if (x < -1.0f) x = -1.0f;
        uint8_t* p = block.data() + i * bytesPerSample_;
        if (isFloat) {
            memcpy(p, &x, 4);
        } else if (bits_ == 16) {
            int32_t v = static_cast<int32_t>(std::lrint(x * 32767.0f));
            p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF;
        } else {
            int32_t v = static_cast<int32_t>(std::lrint(static_cast<double>(x) * 8388607.0));
            p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF;
        }
    }
    bool ok = fwrite(block.data(), bytesPerSample_, count, f_) == count;
    if (ok) samples_ += count;
    return ok;
}

void WavWriter::close() {
    if (!f_) return;
    fflush(f_);
    writeHeader(static_cast<uint32_t>(samples_ * bytesPerSample_));
    fflush(f_);
    fclose(f_);
    f_ = nullptr;
}

} // namespace mc
