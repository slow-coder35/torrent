#ifndef DOWNLOAD_CONFIG_H
#define DOWNLOAD_CONFIG_H

#include <cstdint>
#include <cstdlib>

namespace download_config {

inline constexpr uint32_t block_bytes = 16 * 1024;
inline constexpr unsigned default_request_window = 64;
inline constexpr unsigned max_request_window = 256;

static_assert(block_bytes > 0 && block_bytes <= 16 * 1024);
static_assert(default_request_window > 0 && default_request_window <= max_request_window);

inline unsigned request_window()
{
    static const unsigned window = [] {
        const char* value = std::getenv("TORRENT_REQUEST_WINDOW");
        if (!value) return default_request_window;

        char* end = nullptr;
        const long limit = std::strtol(value, &end, 10);
        if (end == value || *end != '\0' || limit < 1 || limit > max_request_window) {
            return default_request_window;
        }
        return static_cast<unsigned>(limit);
    }();
    return window;
}

} // namespace download_config

#endif
