#pragma once

#ifdef __cplusplus
extern "C" {
#endif

bool switch2_logging_enabled();
void switch2_load_logging_config();
/// A boolean from sdmc:/switch/sts2/override.cfg ("[section]" then "key=true|false|1|0"),
/// or fallback when the file, section or key is missing.
bool switch2_config_flag(const char *section, const char *key, bool fallback);

#ifdef __cplusplus
}
#endif
