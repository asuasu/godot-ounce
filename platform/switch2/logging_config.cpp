#include "logging_config.h"

#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static bool logging_enabled;

bool switch2_logging_enabled() {
    return logging_enabled;
}

static char *trim(char *text) {
    while (*text == ' ' || *text == '\t' || *text == '\r')
        text++;
    char *end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        *--end = 0;
    return text;
}

// Reads override.cfg into buffer; false when it is missing or empty.
static bool read_override(char *buffer, size_t size) {
    int fd = open("sdmc:/switch/sts2/override.cfg", O_RDONLY);
    if (fd < 0)
        return false;
    ssize_t length = read(fd, buffer, size - 1);
    close(fd);
    if (length <= 0)
        return false;
    buffer[length] = 0;
    return true;
}

// The value of key in [section] (trimmed, in buffer), or nullptr.
static char *find_value(char *buffer, const char *section, const char *key) {
    const size_t key_length = strlen(key);
    bool in_section = false;
    char *line = buffer;
    while (line) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        char *text = trim(line);
        if (*text == '[') {
            char *close = strchr(text, ']');
            in_section = close && (size_t)(close - text - 1) == strlen(section) &&
                         strncmp(text + 1, section, close - text - 1) == 0;
        } else if (in_section && strncmp(text, key, key_length) == 0) {
            char *rest = trim(text + key_length);
            if (*rest == '=')
                return trim(rest + 1);
        }
        line = next ? next + 1 : nullptr;
    }
    return nullptr;
}

bool switch2_config_flag(const char *section, const char *key, bool fallback) {
    char buffer[8192];
    if (!read_override(buffer, sizeof(buffer)))
        return fallback;
    const char *value = find_value(buffer, section, key);
    if (!value)
        return fallback;
    if (strcmp(value, "1") == 0 || strcasecmp(value, "true") == 0)
        return true;
    if (strcmp(value, "0") == 0 || strcasecmp(value, "false") == 0)
        return false;
    return fallback;
}

void switch2_load_logging_config() {
    logging_enabled = switch2_config_flag("logging", "enabled", false);
}
