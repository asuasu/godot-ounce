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

void switch2_load_logging_config() {
    logging_enabled = false;
    int fd = open("sdmc:/switch/sts2/override.cfg", O_RDONLY);
    if (fd < 0)
        return;
    char buffer[4096];
    ssize_t length = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    if (length <= 0)
        return;
    buffer[length] = 0;

    bool logging_section = false;
    char *line = buffer;
    while (line) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        char *text = trim(line);
        if (*text == '[') {
            logging_section = strcmp(text, "[logging]") == 0;
        } else if (logging_section && strncmp(text, "enabled", 7) == 0) {
            char *equals = strchr(text, '=');
            if (equals) {
                char *value = trim(equals + 1);
                logging_enabled = strcmp(value, "1") == 0 || strcasecmp(value, "true") == 0;
            }
        }
        line = next ? next + 1 : nullptr;
    }
}
