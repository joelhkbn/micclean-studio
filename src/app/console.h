#pragma once
#include <string>

namespace mc {

// Writes UTF-8 text to stdout whether the exe was started from a pipe (bash, cmd >) or an interactive console.
class Console {
public:
    void init();
    void write(const std::string& s);
    void line(const std::string& s = std::string());
    void printf(const char* fmt, ...);

private:
    void writeRaw(const char* data, size_t len);
};

} // namespace mc
