#include "fmod_compat.h"

#include "fmod_event_map.h"
#include "fmod_vorbis_setup.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/variant/dictionary.h"
#include "modules/vorbis/audio_stream_ogg_vorbis.h"
#include "scene/2d/node_2d.h"
#include "scene/3d/node_3d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#include <ogg/ogg.h>

#include <cstring>

class FmodServer;

struct FmodSampleData {
    String name;
    uint64_t data_offset = 0;
    uint32_t data_size = 0;
    uint32_t sample_count = 0;
    uint32_t frequency = 48000;
    uint32_t setup_id = 0;
    uint32_t loop_begin = 0;
    uint32_t loop_end = 0;
    uint8_t channels = 2;
    bool loop = false;
};

struct FmodBankData {
    String path;
    Vector<FmodSampleData> samples;
    HashMap<int, Ref<AudioStreamOggVorbis>> streams;
};

struct FmodVoice {
    uint64_t id = 0;
    String event_path;
    String bank_path;
    String bus_path;
    AudioStreamPlayer *player = nullptr;
    ObjectID player_id;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool one_shot = true;
    bool start_pending = false;
    int menu_body_sample = -1;
};

static String fmod_bank_path(const char *p_bank) {
    return "res://banks/desktop/" + String(p_bank);
}

static String fmod_bus_for_event(const String &p_path) {
    if (p_path.begins_with("event:/music/") || p_path == "event:/temp/temp_music") {
        return "bus:/master/music";
    }
    if (p_path.begins_with("event:/sfx/ambience/") || p_path.begins_with("event:/ambience/")) {
        return "bus:/master/ambience";
    }
    return "bus:/master/sfx";
}

class FmodPerformanceData : public RefCounted {
    GDCLASS(FmodPerformanceData, RefCounted);

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("get_dsp"), &FmodPerformanceData::get_dsp);
        ClassDB::bind_method(D_METHOD("get_geometry"), &FmodPerformanceData::get_geometry);
        ClassDB::bind_method(D_METHOD("get_stream"), &FmodPerformanceData::get_stream);
        ClassDB::bind_method(D_METHOD("get_update"), &FmodPerformanceData::get_update);
        ClassDB::bind_method(D_METHOD("get_convolution1"), &FmodPerformanceData::get_convolution1);
        ClassDB::bind_method(D_METHOD("get_convolution2"), &FmodPerformanceData::get_convolution2);
        ClassDB::bind_method(D_METHOD("get_studio"), &FmodPerformanceData::get_studio);
        ClassDB::bind_method(D_METHOD("get_currently_allocated"), &FmodPerformanceData::get_currently_allocated);
        ClassDB::bind_method(D_METHOD("get_max_allocated"), &FmodPerformanceData::get_max_allocated);
        ClassDB::bind_method(D_METHOD("get_sample_bytes_read"), &FmodPerformanceData::get_sample_bytes_read);
        ClassDB::bind_method(D_METHOD("get_stream_bytes_read"), &FmodPerformanceData::get_stream_bytes_read);
        ClassDB::bind_method(D_METHOD("get_other_bytes_read"), &FmodPerformanceData::get_other_bytes_read);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dsp", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_dsp");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "geometry", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_geometry");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_stream");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "update", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_update");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "convolution1", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_convolution1");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "convolution2", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_convolution2");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "studio", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_studio");
        ADD_PROPERTY(PropertyInfo(Variant::INT, "currently_allocated", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_currently_allocated");
        ADD_PROPERTY(PropertyInfo(Variant::INT, "max_allocated", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_max_allocated");
        ADD_PROPERTY(PropertyInfo(Variant::INT, "sample_bytes_read", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_sample_bytes_read");
        ADD_PROPERTY(PropertyInfo(Variant::INT, "stream_bytes_read", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_stream_bytes_read");
        ADD_PROPERTY(PropertyInfo(Variant::INT, "other_bytes_read", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_READ_ONLY), "", "get_other_bytes_read");
    }

public:
    float get_dsp() const { return 0.0f; }
    float get_geometry() const { return 0.0f; }
    float get_stream() const { return 0.0f; }
    float get_update() const { return 0.0f; }
    float get_convolution1() const { return 0.0f; }
    float get_convolution2() const { return 0.0f; }
    float get_studio() const { return 0.0f; }
    int get_currently_allocated() const { return 0; }
    int get_max_allocated() const { return 0; }
    int get_sample_bytes_read() const { return 0; }
    int get_stream_bytes_read() const { return 0; }
    int get_other_bytes_read() const { return 0; }
};

class FmodBank : public Resource {
    GDCLASS(FmodBank, Resource);

public:
    String path;
};

class FmodParameterDescription : public RefCounted {
    GDCLASS(FmodParameterDescription, RefCounted);

    String parameter_name;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("get_name"), &FmodParameterDescription::get_name);
        ClassDB::bind_method(D_METHOD("get_id"), &FmodParameterDescription::get_id);
        ClassDB::bind_method(D_METHOD("get_minimum"), &FmodParameterDescription::get_minimum);
        ClassDB::bind_method(D_METHOD("get_maximum"), &FmodParameterDescription::get_maximum);
        ClassDB::bind_method(D_METHOD("get_default_value"), &FmodParameterDescription::get_default_value);
        ClassDB::bind_method(D_METHOD("is_read_only"), &FmodParameterDescription::is_read_only);
        ClassDB::bind_method(D_METHOD("is_automatic"), &FmodParameterDescription::is_automatic);
        ClassDB::bind_method(D_METHOD("is_global"), &FmodParameterDescription::is_global);
        ClassDB::bind_method(D_METHOD("is_discrete"), &FmodParameterDescription::is_discrete);
        ClassDB::bind_method(D_METHOD("is_labeled"), &FmodParameterDescription::is_labeled);
    }

public:
    explicit FmodParameterDescription(const String &p_name = String()) : parameter_name(p_name) {}
    String get_name() const { return parameter_name; }
    uint64_t get_id() const { return 0; }
    float get_minimum() const { return 0.0f; }
    float get_maximum() const { return 1.0f; }
    float get_default_value() const { return 0.0f; }
    bool is_read_only() const { return false; }
    bool is_automatic() const { return false; }
    bool is_global() const { return false; }
    bool is_discrete() const { return false; }
    bool is_labeled() const { return false; }
};

class FmodEventDescription : public Resource {
    GDCLASS(FmodEventDescription, Resource);

    Vector<String> parameters;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("get_parameters"), &FmodEventDescription::get_parameters);
        ClassDB::bind_method(D_METHOD("is_valid"), &FmodEventDescription::is_valid);
    }

public:
    explicit FmodEventDescription(const FmodEventMapEntry *p_entry = nullptr) {
        if (p_entry) {
            for (uint32_t i = 0; i < p_entry->parameter_count; i++) {
                parameters.push_back(FMOD_EVENT_PARAMETERS[p_entry->parameter_offset + i]);
            }
        }
    }

    Array get_parameters() const {
        Array result;
        for (const String &parameter : parameters) {
            result.push_back(memnew(FmodParameterDescription(parameter)));
        }
        return result;
    }
    bool is_valid() const { return true; }
};

class FmodEvent : public Resource {
    GDCLASS(FmodEvent, Resource);

    String event_path;
    uint64_t voice_id = 0;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool paused = false;
    Dictionary parameters;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("start"), &FmodEvent::start);
        ClassDB::bind_method(D_METHOD("play"), &FmodEvent::play);
        ClassDB::bind_method(D_METHOD("stop", "stopMode"), &FmodEvent::stop);
        ClassDB::bind_method(D_METHOD("release"), &FmodEvent::release);
        ClassDB::bind_method(D_METHOD("is_valid"), &FmodEvent::is_valid);
        ClassDB::bind_method(D_METHOD("set_volume", "volume"), &FmodEvent::set_volume);
        ClassDB::bind_method(D_METHOD("get_volume"), &FmodEvent::get_volume);
        ClassDB::bind_method(D_METHOD("set_pitch", "pitch"), &FmodEvent::set_pitch);
        ClassDB::bind_method(D_METHOD("get_pitch"), &FmodEvent::get_pitch);
        ClassDB::bind_method(D_METHOD("set_paused", "paused"), &FmodEvent::set_paused);
        ClassDB::bind_method(D_METHOD("get_paused"), &FmodEvent::get_paused);
        ClassDB::bind_method(D_METHOD("set_parameter_by_name", "parameter_name", "value"), &FmodEvent::set_parameter_by_name);
        ClassDB::bind_method(D_METHOD("get_parameter_by_name", "parameter_name"), &FmodEvent::get_parameter_by_name);
        ClassDB::bind_method(D_METHOD("set_parameter_by_name_with_label", "parameter_name", "label", "ignoreseekspeed"), &FmodEvent::set_parameter_by_name_with_label);
        ClassDB::bind_method(D_METHOD("get_playback_state"), &FmodEvent::get_playback_state);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume", "get_volume");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pitch", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_pitch", "get_pitch");
        ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_paused", "get_paused");
    }

public:
    explicit FmodEvent(const String &p_path = String()) : event_path(p_path) {}
    void start();
    void play() { start(); }
    void stop(int p_stop_mode);
    void release() {}
    bool is_valid() const { return true; }
    void set_volume(float p_volume);
    float get_volume() const { return volume; }
    void set_pitch(float p_pitch);
    float get_pitch() const { return pitch; }
    void set_paused(bool p_paused);
    bool get_paused() const { return paused; }
    void set_parameter_by_name(const String &p_name, float p_value);
    float get_parameter_by_name(const String &p_name) const;
    void set_parameter_by_name_with_label(const String &p_name, const String &p_label, bool p_ignore_seek_speed);
    int get_playback_state() const;
};

class FmodBus : public RefCounted {
    GDCLASS(FmodBus, RefCounted);

    String path;
    bool mute = false;
    bool paused = false;
    float volume = 1.0f;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("get_mute"), &FmodBus::get_mute);
        ClassDB::bind_method(D_METHOD("get_paused"), &FmodBus::get_paused);
        ClassDB::bind_method(D_METHOD("get_volume"), &FmodBus::get_volume);
        ClassDB::bind_method(D_METHOD("set_mute", "mute"), &FmodBus::set_mute);
        ClassDB::bind_method(D_METHOD("set_paused", "paused"), &FmodBus::set_paused);
        ClassDB::bind_method(D_METHOD("set_volume", "volume"), &FmodBus::set_volume);
        ClassDB::bind_method(D_METHOD("stop_all_events", "stopMode"), &FmodBus::stop_all_events);
        ClassDB::bind_method(D_METHOD("is_valid"), &FmodBus::is_valid);
        ClassDB::bind_method(D_METHOD("get_path"), &FmodBus::get_path);
        ClassDB::bind_method(D_METHOD("get_guid"), &FmodBus::get_guid);
        ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mute", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_mute", "get_mute");
        ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_paused", "get_paused");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume", "get_volume");
    }

public:
    explicit FmodBus(const String &p_path = String()) : path(p_path) {}
    bool get_mute() const { return mute; }
    bool get_paused() const { return paused; }
    float get_volume() const { return volume; }
    void set_mute(bool p_mute);
    void set_paused(bool p_paused);
    void set_volume(float p_volume);
    void stop_all_events(int p_stop_mode);
    bool is_valid() const { return true; }
    String get_path() const { return path; }
    String get_guid() const { return String(); }
};

class FmodServer : public Object {
    GDCLASS(FmodServer, Object);

    HashMap<String, FmodBankData *> banks;
    HashMap<uint64_t, FmodVoice> voices;
    HashMap<String, Ref<FmodBus>> buses;
    HashSet<String> warned_events;
    Dictionary global_parameters;

    friend class FmodEvent;
    uint64_t next_voice_id = 1;
    uint32_t random_state = 0x53545332;

    static uint64_t find_fsb5(const Ref<FileAccess> &p_file);
    bool parse_bank(FmodBankData *p_bank);
    Ref<AudioStreamOggVorbis> get_stream(FmodBankData *p_bank, int p_sample);
    Ref<AudioStreamOggVorbis> rebuild_stream(const FmodSampleData &p_sample, Vector<uint8_t> &p_data);
    const FmodEventMapEntry *find_event(const String &p_path) const;
    FmodBankData *find_loaded_bank(const String &p_path) const;
    AudioStreamPlayer *get_player(const FmodVoice &p_voice) const;
    void release_player(FmodVoice &p_voice);
    void apply_voice_bus(FmodVoice &p_voice);
    bool play_voice_sample(FmodVoice &p_voice, int p_sample, bool p_loop);
    void stop_voice(uint64_t p_id);
    uint32_t random_index(uint32_t p_count);

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("init"), &FmodServer::init);
        ClassDB::bind_method(D_METHOD("update"), &FmodServer::update);
        ClassDB::bind_method(D_METHOD("notification", "what"), &FmodServer::notification);
        ClassDB::bind_method(D_METHOD("shutdown"), &FmodServer::shutdown);
        ClassDB::bind_method(D_METHOD("play_one_shot", "event_name"), &FmodServer::play_one_shot);
        ClassDB::bind_method(D_METHOD("play_music", "music"), &FmodServer::play_music);
        ClassDB::bind_method(D_METHOD("stop_music"), &FmodServer::stop_music);
        ClassDB::bind_method(D_METHOD("set_global_parameter_by_name", "parameter_name", "value"), &FmodServer::set_global_parameter_by_name);
        ClassDB::bind_method(D_METHOD("get_global_parameter_by_name", "parameter_name"), &FmodServer::get_global_parameter_by_name);
        ClassDB::bind_method(D_METHOD("load_bank", "pathToBank", "flag"), &FmodServer::load_bank);
        ClassDB::bind_method(D_METHOD("unload_bank", "pathToBank"), &FmodServer::unload_bank);
        ClassDB::bind_method(D_METHOD("wait_for_all_loads"), &FmodServer::wait_for_all_loads);
        ClassDB::bind_method(D_METHOD("banks_still_loading"), &FmodServer::banks_still_loading);
        ClassDB::bind_method(D_METHOD("create_event_instance", "eventPath"), &FmodServer::create_event_instance);
        ClassDB::bind_method(D_METHOD("get_event", "eventPath"), &FmodServer::get_event);
        ClassDB::bind_method(D_METHOD("check_event_path", "eventPath"), &FmodServer::check_event_path);
        ClassDB::bind_method(D_METHOD("get_bus", "busPath"), &FmodServer::get_bus);
        ClassDB::bind_method(D_METHOD("get_performance_data"), &FmodServer::get_performance_data);
    }

public:
    static FmodServer *singleton;

    FmodServer() { singleton = this; }
    ~FmodServer() override;

    void init() {}
    void update();
    void notification(int p_what) {}
    void shutdown();
    void play_one_shot(const String &p_event_name) { start_event(p_event_name, 1.0f, 1.0f); }
    void play_music(const String &p_music) { start_event(p_music, 1.0f, 1.0f); }
    void stop_music();
    void set_global_parameter_by_name(const String &p_parameter_name, float p_value) { global_parameters[p_parameter_name] = p_value; }
    float get_global_parameter_by_name(const String &p_parameter_name) const { return global_parameters.get(p_parameter_name, 0.0f); }
    Ref<FmodBank> load_bank(const String &p_path, unsigned int p_flag);
    void unload_bank(const String &p_path);
    void wait_for_all_loads() {}
    bool banks_still_loading() const { return false; }
    Ref<FmodEvent> create_event_instance(const String &p_event_path) { return memnew(FmodEvent(p_event_path)); }
    Ref<FmodEventDescription> get_event(const String &p_event_path);
    bool check_event_path(const String &p_event_path) const;
    Ref<FmodBus> get_bus(const String &p_bus_path);
    Ref<FmodPerformanceData> get_performance_data() { return memnew(FmodPerformanceData); }

    uint64_t start_event(const String &p_path, float p_volume, float p_pitch);
    void set_voice_volume(uint64_t p_id, float p_volume);
    void set_voice_pitch(uint64_t p_id, float p_pitch);
    void set_voice_paused(uint64_t p_id, bool p_paused);
    bool is_voice_playing(uint64_t p_id) const;
    void apply_bus(const String &p_path);
    void stop_bus(const String &p_path);
};

FmodServer *FmodServer::singleton = nullptr;

void FmodEvent::start() {
    if (FmodServer::singleton) {
        if (voice_id) {
            FmodServer::singleton->stop_voice(voice_id);
        }
        voice_id = FmodServer::singleton->start_event(event_path, volume, pitch);
        FmodServer::singleton->set_voice_paused(voice_id, paused);
    }
}

void FmodEvent::stop(int p_stop_mode) {
    if (FmodServer::singleton && voice_id) {
        FmodServer::singleton->stop_voice(voice_id);
    }
    voice_id = 0;
}

void FmodEvent::set_volume(float p_volume) {
    volume = MAX(p_volume, 0.0f);
    if (FmodServer::singleton) {
        FmodServer::singleton->set_voice_volume(voice_id, volume);
    }
}

void FmodEvent::set_pitch(float p_pitch) {
    pitch = MAX(p_pitch, 0.01f);
    if (FmodServer::singleton) {
        FmodServer::singleton->set_voice_pitch(voice_id, pitch);
    }
}

void FmodEvent::set_paused(bool p_paused) {
    paused = p_paused;
    if (FmodServer::singleton) {
        FmodServer::singleton->set_voice_paused(voice_id, paused);
    }
}

void FmodEvent::set_parameter_by_name(const String &p_name, float p_value) {
    parameters[p_name] = p_value;
    if (p_name == "loop" && p_value != 0.0f) {
        stop(1);
    }
}

float FmodEvent::get_parameter_by_name(const String &p_name) const {
    return parameters.get(p_name, 0.0f);
}

void FmodEvent::set_parameter_by_name_with_label(const String &p_name, const String &p_label, bool p_ignore_seek_speed) {
    parameters[p_name] = p_label;
}

int FmodEvent::get_playback_state() const {
    return FmodServer::singleton && FmodServer::singleton->is_voice_playing(voice_id) ? 0 : 2;
}

void FmodBus::set_mute(bool p_mute) {
    mute = p_mute;
    if (FmodServer::singleton) {
        FmodServer::singleton->apply_bus(path);
    }
}

void FmodBus::set_paused(bool p_paused) {
    paused = p_paused;
    if (FmodServer::singleton) {
        FmodServer::singleton->apply_bus(path);
    }
}

void FmodBus::set_volume(float p_volume) {
    volume = MAX(p_volume, 0.0f);
    if (FmodServer::singleton) {
        FmodServer::singleton->apply_bus(path);
    }
}

void FmodBus::stop_all_events(int p_stop_mode) {
    if (FmodServer::singleton) {
        FmodServer::singleton->stop_bus(path);
    }
}

uint64_t FmodServer::find_fsb5(const Ref<FileAccess> &p_file) {
    Vector<uint8_t> buffer;
    buffer.resize(65536);
    const uint64_t length = p_file->get_length();
    uint64_t offset = 0;
    while (offset + 4 <= length) {
        p_file->seek(offset);
        const uint64_t bytes = p_file->get_buffer(buffer.ptrw(), MIN<uint64_t>(buffer.size(), length - offset));
        for (uint64_t i = 0; i + 4 <= bytes; i++) {
            if (memcmp(buffer.ptr() + i, "FSB5", 4) == 0) {
                return offset + i;
            }
        }
        if (bytes < 4 || offset + bytes >= length) {
            break;
        }
        offset += bytes - 3;
    }
    return 0;
}

bool FmodServer::parse_bank(FmodBankData *p_bank) {
    Ref<FileAccess> file = FileAccess::open(p_bank->path, FileAccess::READ);
    ERR_FAIL_COND_V_MSG(file.is_null(), false, "FMOD bank cannot be opened: " + p_bank->path);
    const uint64_t fsb_offset = find_fsb5(file);
    ERR_FAIL_COND_V_MSG(fsb_offset == 0, false, "FMOD bank has no FSB5 data: " + p_bank->path);

    file->seek(fsb_offset);
    const uint32_t magic = file->get_32();
    const uint32_t version = file->get_32();
    const uint32_t sample_count = file->get_32();
    const uint32_t sample_headers_size = file->get_32();
    const uint32_t name_table_size = file->get_32();
    const uint32_t sample_data_size = file->get_32();
    const uint32_t codec = file->get_32();
    const uint32_t base_header_size = version == 1 ? 60 : 64;
    ERR_FAIL_COND_V_MSG(magic != 0x35425346 || version > 1 || codec != 15, false, "Unsupported FSB bank: " + p_bank->path);
    ERR_FAIL_COND_V_MSG(sample_count == 0 || sample_count > 65535, false, "Invalid FSB sample count");
    ERR_FAIL_COND_V_MSG(fsb_offset + base_header_size + sample_headers_size + name_table_size + sample_data_size > file->get_length(), false, "Truncated FSB bank");

    static const uint32_t frequencies[] = { 4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
    static const uint8_t channel_counts[] = { 1, 2, 6, 8 };
    const uint64_t headers_offset = fsb_offset + base_header_size;
    const uint64_t names_offset = headers_offset + sample_headers_size;
    const uint64_t data_offset = names_offset + name_table_size;
    p_bank->samples.resize(sample_count);

    file->seek(headers_offset);
    for (uint32_t i = 0; i < sample_count; i++) {
        const uint64_t encoded = file->get_64();
        FmodSampleData &sample = p_bank->samples.ptrw()[i];
        sample.sample_count = (encoded >> 34) & 0x3fffffff;
        sample.data_offset = data_offset + (((encoded >> 7) & 0x07ffffff) << 5);
        sample.channels = channel_counts[(encoded >> 5) & 3];
        const uint32_t frequency_id = (encoded >> 1) & 15;
        sample.frequency = frequency_id < 11 ? frequencies[frequency_id] : 0;

        if (encoded & 1) {
            bool more = true;
            while (more) {
                const uint32_t chunk = file->get_32();
                more = chunk & 1;
                const uint32_t chunk_size = (chunk >> 1) & 0x00ffffff;
                const uint32_t chunk_type = (chunk >> 25) & 0x7f;
                const uint64_t payload = file->get_position();
                if (chunk_type == 1 && chunk_size >= 1) {
                    sample.channels = file->get_8();
                } else if (chunk_type == 2 && chunk_size >= 4) {
                    sample.frequency = file->get_32();
                } else if (chunk_type == 3 && chunk_size >= 8) {
                    sample.loop = true;
                    sample.loop_begin = file->get_32();
                    sample.loop_end = file->get_32() + 1;
                } else if (chunk_type == 11 && chunk_size >= 4) {
                    sample.setup_id = file->get_32();
                }
                file->seek(payload + chunk_size);
            }
        }
    }

    for (uint32_t i = 0; i < sample_count; i++) {
        FmodSampleData &sample = p_bank->samples.ptrw()[i];
        if (i + 1 < sample_count) {
            sample.data_size = p_bank->samples[i + 1].data_offset - sample.data_offset;
        } else {
            sample.data_size = data_offset + sample_data_size - sample.data_offset;
        }
        if (name_table_size == 0) {
            sample.name = itos(i);
            continue;
        }
        file->seek(names_offset + i * 4);
        const uint32_t name_offset = file->get_32();
        file->seek(names_offset + name_offset);
        Vector<char> name;
        while (file->get_position() < names_offset + name_table_size && name.size() < 512) {
            const char c = file->get_8();
            if (c == 0) {
                break;
            }
            name.push_back(c);
        }
        name.push_back(0);
        sample.name = String::utf8(name.ptr());
    }
    return true;
}

static void append_ogg_page(Vector<uint8_t> &p_output, const ogg_page &p_page) {
    const int offset = p_output.size();
    p_output.resize(offset + p_page.header_len + p_page.body_len);
    memcpy(p_output.ptrw() + offset, p_page.header, p_page.header_len);
    memcpy(p_output.ptrw() + offset + p_page.header_len, p_page.body, p_page.body_len);
}

static bool append_ogg_pages(ogg_stream_state &p_stream, Vector<uint8_t> &p_output, bool p_flush) {
    ogg_page page;
    while (ogg_stream_pageout(&p_stream, &page) != 0) {
        append_ogg_page(p_output, page);
    }
    if (p_flush) {
        while (ogg_stream_flush(&p_stream, &page) != 0) {
            append_ogg_page(p_output, page);
        }
    }
    return true;
}

static void store_32le(uint8_t *p_destination, uint32_t p_value) {
    p_destination[0] = p_value;
    p_destination[1] = p_value >> 8;
    p_destination[2] = p_value >> 16;
    p_destination[3] = p_value >> 24;
}

Ref<AudioStreamOggVorbis> FmodServer::rebuild_stream(const FmodSampleData &p_sample, Vector<uint8_t> &p_data) {
    ERR_FAIL_COND_V_MSG(p_sample.setup_id != FSB_VORBIS_SETUP_C4C30A29_ID, Ref<AudioStreamOggVorbis>(), "Unsupported FSB Vorbis setup ID");
    ERR_FAIL_COND_V_MSG(p_sample.channels == 0 || p_sample.frequency == 0, Ref<AudioStreamOggVorbis>(), "Invalid FSB sample format");

    Vector<uint8_t> block_flags;
    oggpack_buffer setup_reader;
    oggpack_readinit(&setup_reader, const_cast<uint8_t *>(FSB_VORBIS_SETUP_C4C30A29), FSB_VORBIS_SETUP_C4C30A29_SIZE);
    oggpack_adv(&setup_reader, FSB_VORBIS_SETUP_C4C30A29_SEEK_BIT);
    const int mode_count = oggpack_read(&setup_reader, 6) + 1;
    for (int i = 0; i < mode_count; i++) {
        block_flags.push_back(oggpack_read1(&setup_reader));
        oggpack_adv(&setup_reader, 40);
    }
    int mode_bits = 0;
    while ((1 << mode_bits) < mode_count) {
        mode_bits++;
    }

    struct RawPacket {
        uint32_t offset;
        uint16_t size;
    };
    Vector<RawPacket> packets;
    uint32_t position = 0;
    while (position + 2 <= p_data.size()) {
        const uint16_t size = p_data[position] | (p_data[position + 1] << 8);
        position += 2;
        if (size == 0 || size == 0xffff) {
            break;
        }
        ERR_FAIL_COND_V_MSG(position + size > p_data.size(), Ref<AudioStreamOggVorbis>(), "Truncated FSB Vorbis packet");
        packets.push_back({ position, size });
        position += size;
    }
    ERR_FAIL_COND_V_MSG(packets.is_empty(), Ref<AudioStreamOggVorbis>(), "FSB sample has no Vorbis packets");

    ogg_stream_state stream;
    ERR_FAIL_COND_V(ogg_stream_init(&stream, 0x53545332) != 0, Ref<AudioStreamOggVorbis>());
    Vector<uint8_t> output;
    uint8_t info[30] = { 1, 'v', 'o', 'r', 'b', 'i', 's' };
    info[11] = p_sample.channels;
    store_32le(info + 12, p_sample.frequency);
    info[28] = 0xb8;
    info[29] = 1;
    uint8_t comment[25] = { 3, 'v', 'o', 'r', 'b', 'i', 's', 9, 0, 0, 0, 'o', 'u', 'n', 'c', 'e', 'f', 'm', 'o', 'd' };
    comment[24] = 1;

    ogg_packet packet = {};
    packet.packet = info;
    packet.bytes = sizeof(info);
    packet.b_o_s = 1;
    packet.packetno = 0;
    ogg_stream_packetin(&stream, &packet);
    packet = {};
    packet.packet = comment;
    packet.bytes = sizeof(comment);
    packet.packetno = 1;
    ogg_stream_packetin(&stream, &packet);
    packet = {};
    packet.packet = const_cast<uint8_t *>(FSB_VORBIS_SETUP_C4C30A29);
    packet.bytes = FSB_VORBIS_SETUP_C4C30A29_SIZE;
    packet.packetno = 2;
    ogg_stream_packetin(&stream, &packet);
    append_ogg_pages(stream, output, true);

    int64_t granule_position = 0;
    uint32_t previous_block_size = 0;
    for (int i = 0; i < packets.size(); i++) {
        const RawPacket &raw = packets[i];
        uint32_t block_size = 0;
        oggpack_buffer packet_reader;
        oggpack_readinit(&packet_reader, p_data.ptrw() + raw.offset, raw.size);
        if (oggpack_read1(&packet_reader) == 0) {
            const int mode = oggpack_read(&packet_reader, mode_bits);
            block_size = mode >= 0 && mode < block_flags.size() && block_flags[mode] ? 2048 : 256;
        }
        granule_position = previous_block_size == 0 ? 0 : granule_position + (block_size + previous_block_size) / 4;
        granule_position = MIN<int64_t>(granule_position, p_sample.sample_count);
        previous_block_size = block_size;

        packet = {};
        packet.packet = p_data.ptrw() + raw.offset;
        packet.bytes = raw.size;
        packet.e_o_s = i == packets.size() - 1;
        packet.granulepos = granule_position;
        packet.packetno = i + 3;
        ogg_stream_packetin(&stream, &packet);
        append_ogg_pages(stream, output, packet.e_o_s != 0);
    }
    ogg_stream_clear(&stream);

    Ref<AudioStreamOggVorbis> audio = AudioStreamOggVorbis::load_from_buffer(output);
    ERR_FAIL_COND_V_MSG(audio.is_null(), Ref<AudioStreamOggVorbis>(), "Could not decode reconstructed FSB Vorbis sample: " + p_sample.name);
    return audio;
}

Ref<AudioStreamOggVorbis> FmodServer::get_stream(FmodBankData *p_bank, int p_sample) {
    ERR_FAIL_INDEX_V(p_sample, p_bank->samples.size(), Ref<AudioStreamOggVorbis>());
    Ref<AudioStreamOggVorbis> *cached = p_bank->streams.getptr(p_sample);
    if (cached) {
        return *cached;
    }
    const FmodSampleData &sample = p_bank->samples[p_sample];
    Ref<FileAccess> file = FileAccess::open(p_bank->path, FileAccess::READ);
    ERR_FAIL_COND_V(file.is_null(), Ref<AudioStreamOggVorbis>());
    file->seek(sample.data_offset);
    Vector<uint8_t> data = file->get_buffer(sample.data_size);
    ERR_FAIL_COND_V(data.size() != sample.data_size, Ref<AudioStreamOggVorbis>());
    Ref<AudioStreamOggVorbis> stream = rebuild_stream(sample, data);
    if (stream.is_valid()) {
        p_bank->streams[p_sample] = stream;
    }
    return stream;
}

const FmodEventMapEntry *FmodServer::find_event(const String &p_path) const {
    const CharString path = p_path.utf8();
    int low = 0;
    int high = FMOD_EVENT_MAP_COUNT - 1;
    while (low <= high) {
        const int middle = (low + high) / 2;
        const int comparison = strcmp(path.get_data(), FMOD_EVENT_MAP[middle].path);
        if (comparison == 0) {
            int first = middle;
            while (first > 0 && p_path == FMOD_EVENT_MAP[first - 1].path) {
                first--;
            }
            return &FMOD_EVENT_MAP[first];
        }
        if (comparison < 0) {
            high = middle - 1;
        } else {
            low = middle + 1;
        }
    }
    return nullptr;
}

FmodBankData *FmodServer::find_loaded_bank(const String &p_path) const {
    FmodBankData *const *bank = banks.getptr(p_path);
    return bank ? *bank : nullptr;
}

AudioStreamPlayer *FmodServer::get_player(const FmodVoice &p_voice) const {
    return Object::cast_to<AudioStreamPlayer>(ObjectDB::get_instance(p_voice.player_id));
}

void FmodServer::release_player(FmodVoice &p_voice) {
    AudioStreamPlayer *player = get_player(p_voice);
    if (player) {
        player->stop();
        player->queue_free();
    }
    p_voice.player = nullptr;
    p_voice.player_id = uint64_t(0);
}

void FmodServer::apply_voice_bus(FmodVoice &p_voice) {
    AudioStreamPlayer *player = get_player(p_voice);
    if (!player) {
        return;
    }
    float effective_volume = p_voice.volume;
    bool effective_mute = false;
    bool effective_paused = false;
    const Ref<FmodBus> *master = buses.getptr("bus:/master");
    const Ref<FmodBus> *category = buses.getptr(p_voice.bus_path);
    if (master && master->is_valid()) {
        effective_volume *= (*master)->get_volume();
        effective_mute = effective_mute || (*master)->get_mute();
        effective_paused = effective_paused || (*master)->get_paused();
    }
    if (category && category->is_valid()) {
        effective_volume *= (*category)->get_volume();
        effective_mute = effective_mute || (*category)->get_mute();
        effective_paused = effective_paused || (*category)->get_paused();
    }
    player->set_volume_linear(effective_mute ? 0.0f : effective_volume);
    player->set_stream_paused(effective_paused);
}

bool FmodServer::play_voice_sample(FmodVoice &p_voice, int p_sample, bool p_loop) {
    FmodBankData *bank = find_loaded_bank(p_voice.bank_path);
    if (!bank) {
        return false;
    }
    Ref<AudioStreamOggVorbis> stream = get_stream(bank, p_sample);
    if (stream.is_null()) {
        return false;
    }
    SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
    if (!tree || !tree->get_root()) {
        return false;
    }
    release_player(p_voice);
    stream->set_loop(p_loop);
    AudioStreamPlayer *player = memnew(AudioStreamPlayer);
    player->set_stream(stream);
    player->set_pitch_scale(p_voice.pitch);
    p_voice.player = player;
    p_voice.player_id = player->get_instance_id();
    tree->get_root()->call_deferred("add_child", player);
    apply_voice_bus(p_voice);
    p_voice.start_pending = true;
    return true;
}

void FmodServer::stop_voice(uint64_t p_id) {
    FmodVoice *voice = voices.getptr(p_id);
    if (!voice) {
        return;
    }
    release_player(*voice);
    voices.erase(p_id);
}

uint32_t FmodServer::random_index(uint32_t p_count) {
    if (p_count <= 1) {
        return 0;
    }
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state % p_count;
}

uint64_t FmodServer::start_event(const String &p_path, float p_volume, float p_pitch) {
    const FmodEventMapEntry *entry = find_event(p_path);
    if (!entry || entry->sample_count == 0) {
        if (!warned_events.has(p_path)) {
            WARN_PRINT("FMOD event is not mapped: " + p_path);
            warned_events.insert(p_path);
        }
        return 0;
    }
    FmodBankData *bank = nullptr;
    for (const FmodEventMapEntry *candidate = entry; candidate < FMOD_EVENT_MAP + FMOD_EVENT_MAP_COUNT && p_path == candidate->path; candidate++) {
        bank = find_loaded_bank(fmod_bank_path(candidate->bank));
        if (bank) {
            entry = candidate;
            break;
        }
    }
    if (!bank) {
        if (!warned_events.has(p_path)) {
            WARN_PRINT("FMOD bank is not loaded for event: " + p_path);
            warned_events.insert(p_path);
        }
        return 0;
    }

    while (voices.size() >= 23) {
        uint64_t oldest = 0;
        for (const KeyValue<uint64_t, FmodVoice> &voice : voices) {
            if (voice.value.one_shot && (oldest == 0 || voice.key < oldest)) {
                oldest = voice.key;
            }
        }
        if (oldest == 0) {
            break;
        }
        stop_voice(oldest);
    }
    ERR_FAIL_COND_V_MSG(voices.size() >= 23, 0, "FMOD voice limit reached");

    const bool menu = p_path == "event:/music/menu_update" || p_path == "event:/music/menu/menu_1";
    const bool music = fmod_bus_for_event(p_path) == "bus:/master/music";
    const bool ambience = fmod_bus_for_event(p_path) == "bus:/master/ambience";
    uint32_t chosen_position = random_index(entry->sample_count);
    int menu_body_sample = -1;

    if (music || ambience) {
        uint32_t longest = 0;
        for (uint32_t i = 0; i < entry->sample_count; i++) {
            const int sample_index = FMOD_EVENT_SAMPLE_INDICES[entry->sample_offset + i];
            if (sample_index >= bank->samples.size()) {
                continue;
            }
            if (bank->samples[sample_index].sample_count > bank->samples[FMOD_EVENT_SAMPLE_INDICES[entry->sample_offset + longest]].sample_count) {
                longest = i;
            }
            if (menu && bank->samples[sample_index].name == "STS2_Menu_v3_Body") {
                menu_body_sample = sample_index;
            }
        }
        chosen_position = longest;
    }
    if (!music && !ambience) {
        Vector<uint32_t> primary_layers;
        for (uint32_t i = 0; i < entry->sample_count; i++) {
            const int sample_index = FMOD_EVENT_SAMPLE_INDICES[entry->sample_offset + i];
            if (sample_index >= bank->samples.size()) {
                continue;
            }
            const String name = bank->samples[sample_index].name.to_lower();
            if (name.contains("layer1") || name.contains("layer_1") || name.contains("_base") || name.contains("base_")) {
                primary_layers.push_back(i);
            }
        }
        if (!primary_layers.is_empty()) {
            chosen_position = primary_layers[random_index(primary_layers.size())];
        }
    }
    if (menu) {
        Vector<uint32_t> intros;
        for (uint32_t i = 0; i < entry->sample_count; i++) {
            const int sample_index = FMOD_EVENT_SAMPLE_INDICES[entry->sample_offset + i];
            if (sample_index < bank->samples.size() && bank->samples[sample_index].name.contains("_Intro_")) {
                intros.push_back(i);
            }
        }
        if (!intros.is_empty()) {
            chosen_position = intros[random_index(intros.size())];
        }
    }

    const int sample_index = FMOD_EVENT_SAMPLE_INDICES[entry->sample_offset + chosen_position];
    FmodVoice voice;
    voice.id = next_voice_id++;
    voice.event_path = p_path;
    voice.bank_path = fmod_bank_path(entry->bank);
    voice.bus_path = fmod_bus_for_event(p_path);
    voice.volume = p_volume;
    voice.pitch = p_pitch;
    voice.one_shot = !music && !ambience;
    voice.menu_body_sample = menu ? menu_body_sample : -1;
    if (!play_voice_sample(voice, sample_index, (music || ambience) && !menu)) {
        return 0;
    }
    voices.insert(voice.id, voice);
    return voice.id;
}

void FmodServer::update() {
    Vector<uint64_t> expired;
    for (const KeyValue<uint64_t, FmodVoice> &item : voices) {
        const FmodVoice &voice = item.value;
        AudioStreamPlayer *player = get_player(voice);
        if (voice.start_pending) {
            if (!player) {
                expired.push_back(item.key);
            } else if (player->is_inside_tree()) {
                player->play();
                voices.getptr(item.key)->start_pending = false;
            }
            continue;
        }
        if (player && player->is_playing()) {
            continue;
        }
        if (voice.menu_body_sample >= 0) {
            FmodVoice *mutable_voice = voices.getptr(item.key);
            if (mutable_voice && play_voice_sample(*mutable_voice, mutable_voice->menu_body_sample, true)) {
                mutable_voice->menu_body_sample = -1;
                continue;
            }
        }
        expired.push_back(item.key);
    }
    for (uint64_t id : expired) {
        stop_voice(id);
    }
}

FmodServer::~FmodServer() {
    shutdown();
    singleton = nullptr;
}

void FmodServer::shutdown() {
    Vector<uint64_t> ids;
    for (const KeyValue<uint64_t, FmodVoice> &voice : voices) {
        ids.push_back(voice.key);
    }
    for (uint64_t id : ids) {
        stop_voice(id);
    }
    for (const KeyValue<String, FmodBankData *> &bank : banks) {
        memdelete(bank.value);
    }
    banks.clear();
    buses.clear();
    warned_events.clear();
}

void FmodServer::stop_music() {
    Vector<uint64_t> ids;
    for (const KeyValue<uint64_t, FmodVoice> &voice : voices) {
        if (voice.value.bus_path == "bus:/master/music") {
            ids.push_back(voice.key);
        }
    }
    for (uint64_t id : ids) {
        stop_voice(id);
    }
}

Ref<FmodBank> FmodServer::load_bank(const String &p_path, unsigned int p_flag) {
    Ref<FmodBank> handle = memnew(FmodBank);
    handle->path = p_path;
    if (p_path.ends_with(".strings.bank")) {
        return handle;
    }
    if (banks.has(p_path)) {
        return handle;
    }
    FmodBankData *bank = memnew(FmodBankData);
    bank->path = p_path;
    if (!parse_bank(bank)) {
        memdelete(bank);
        return Ref<FmodBank>();
    }
    banks[p_path] = bank;
    return handle;
}

void FmodServer::unload_bank(const String &p_path) {
    FmodBankData *bank = find_loaded_bank(p_path);
    if (!bank) {
        return;
    }
    Vector<uint64_t> ids;
    for (const KeyValue<uint64_t, FmodVoice> &voice : voices) {
        if (voice.value.bank_path == p_path) {
            ids.push_back(voice.key);
        }
    }
    for (uint64_t id : ids) {
        stop_voice(id);
    }
    banks.erase(p_path);
    memdelete(bank);
}

Ref<FmodEventDescription> FmodServer::get_event(const String &p_event_path) {
    const FmodEventMapEntry *entry = find_event(p_event_path);
    return entry ? Ref<FmodEventDescription>(memnew(FmodEventDescription(entry))) : Ref<FmodEventDescription>();
}

bool FmodServer::check_event_path(const String &p_event_path) const {
    const FmodEventMapEntry *entry = find_event(p_event_path);
    for (const FmodEventMapEntry *candidate = entry; candidate && candidate < FMOD_EVENT_MAP + FMOD_EVENT_MAP_COUNT && p_event_path == candidate->path; candidate++) {
        if (banks.has(fmod_bank_path(candidate->bank))) {
            return true;
        }
    }
    return false;
}

Ref<FmodBus> FmodServer::get_bus(const String &p_bus_path) {
    Ref<FmodBus> *existing = buses.getptr(p_bus_path);
    if (existing) {
        return *existing;
    }
    Ref<FmodBus> bus = memnew(FmodBus(p_bus_path));
    buses[p_bus_path] = bus;
    return bus;
}

void FmodServer::set_voice_volume(uint64_t p_id, float p_volume) {
    FmodVoice *voice = voices.getptr(p_id);
    if (voice) {
        voice->volume = p_volume;
        apply_voice_bus(*voice);
    }
}

void FmodServer::set_voice_pitch(uint64_t p_id, float p_pitch) {
    FmodVoice *voice = voices.getptr(p_id);
    if (voice) {
        voice->pitch = p_pitch;
        AudioStreamPlayer *player = get_player(*voice);
        if (player) {
            player->set_pitch_scale(p_pitch);
        }
    }
}

void FmodServer::set_voice_paused(uint64_t p_id, bool p_paused) {
    FmodVoice *voice = voices.getptr(p_id);
    if (voice) {
        AudioStreamPlayer *player = get_player(*voice);
        if (player) {
            player->set_stream_paused(p_paused);
        }
    }
}

bool FmodServer::is_voice_playing(uint64_t p_id) const {
    const FmodVoice *voice = voices.getptr(p_id);
    if (!voice) {
        return false;
    }
    AudioStreamPlayer *player = get_player(*voice);
    return player && player->is_playing();
}

void FmodServer::apply_bus(const String &p_path) {
    for (KeyValue<uint64_t, FmodVoice> &voice : voices) {
        if (p_path == "bus:/" || p_path == "bus:/master" || voice.value.bus_path == p_path) {
            apply_voice_bus(voice.value);
        }
    }
}

void FmodServer::stop_bus(const String &p_path) {
    Vector<uint64_t> ids;
    for (const KeyValue<uint64_t, FmodVoice> &voice : voices) {
        if (p_path == "bus:/" || p_path == "bus:/master" || voice.value.bus_path == p_path) {
            ids.push_back(voice.key);
        }
    }
    for (uint64_t id : ids) {
        stop_voice(id);
    }
}

class FmodBankLoader : public Node {
    GDCLASS(FmodBankLoader, Node);

    Array bank_paths;
    Vector<String> loaded_paths;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("set_bank_paths", "p_paths"), &FmodBankLoader::set_bank_paths);
        ClassDB::bind_method(D_METHOD("get_bank_paths"), &FmodBankLoader::get_bank_paths);
        ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "bank_paths"), "set_bank_paths", "get_bank_paths");
    }

    void load_banks() {
        if (!FmodServer::singleton) {
            return;
        }
        for (int i = 0; i < bank_paths.size(); i++) {
            const String path = bank_paths[i];
            if (FmodServer::singleton->load_bank(path, 0).is_valid()) {
                loaded_paths.push_back(path);
            }
        }
    }

    void unload_banks() {
        if (FmodServer::singleton) {
            for (const String &path : loaded_paths) {
                FmodServer::singleton->unload_bank(path);
            }
        }
        loaded_paths.clear();
    }

    void _notification(int p_what) {
        if (p_what == NOTIFICATION_ENTER_TREE) {
            load_banks();
        } else if (p_what == NOTIFICATION_EXIT_TREE) {
            unload_banks();
        }
    }

public:
    void set_bank_paths(const Array &p_paths) { bank_paths = p_paths; }
    Array get_bank_paths() const { return bank_paths; }
};

class FmodEventEmitter2D : public Node2D {
    GDCLASS(FmodEventEmitter2D, Node2D);
    String event_name;
    float volume = 1.0f;
    Ref<FmodEvent> event;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("play"), &FmodEventEmitter2D::play);
        ClassDB::bind_method(D_METHOD("stop"), &FmodEventEmitter2D::stop);
        ClassDB::bind_method(D_METHOD("set_event_name", "name"), &FmodEventEmitter2D::set_event_name);
        ClassDB::bind_method(D_METHOD("get_event_name"), &FmodEventEmitter2D::get_event_name);
        ClassDB::bind_method(D_METHOD("set_volume", "volume"), &FmodEventEmitter2D::set_volume);
        ClassDB::bind_method(D_METHOD("get_volume"), &FmodEventEmitter2D::get_volume);
        ADD_PROPERTY(PropertyInfo(Variant::STRING, "event_name"), "set_event_name", "get_event_name");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume"), "set_volume", "get_volume");
    }

public:
    void play() {
        if (FmodServer::singleton) {
            event = FmodServer::singleton->create_event_instance(event_name);
            event->set_volume(volume);
            event->start();
        }
    }
    void stop() { if (event.is_valid()) event->stop(0); }
    void set_event_name(const String &p_name) { event_name = p_name; }
    String get_event_name() const { return event_name; }
    void set_volume(float p_volume) { volume = p_volume; if (event.is_valid()) event->set_volume(volume); }
    float get_volume() const { return volume; }
};

class FmodEventEmitter3D : public Node3D {
    GDCLASS(FmodEventEmitter3D, Node3D);
    String event_name;
    float volume = 1.0f;
    Ref<FmodEvent> event;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("play"), &FmodEventEmitter3D::play);
        ClassDB::bind_method(D_METHOD("stop"), &FmodEventEmitter3D::stop);
        ClassDB::bind_method(D_METHOD("set_event_name", "name"), &FmodEventEmitter3D::set_event_name);
        ClassDB::bind_method(D_METHOD("get_event_name"), &FmodEventEmitter3D::get_event_name);
        ClassDB::bind_method(D_METHOD("set_volume", "volume"), &FmodEventEmitter3D::set_volume);
        ClassDB::bind_method(D_METHOD("get_volume"), &FmodEventEmitter3D::get_volume);
        ADD_PROPERTY(PropertyInfo(Variant::STRING, "event_name"), "set_event_name", "get_event_name");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume"), "set_volume", "get_volume");
    }

public:
    void play() {
        if (FmodServer::singleton) {
            event = FmodServer::singleton->create_event_instance(event_name);
            event->set_volume(volume);
            event->start();
        }
    }
    void stop() { if (event.is_valid()) event->stop(0); }
    void set_event_name(const String &p_name) { event_name = p_name; }
    String get_event_name() const { return event_name; }
    void set_volume(float p_volume) { volume = p_volume; if (event.is_valid()) event->set_volume(volume); }
    float get_volume() const { return volume; }
};

class FmodListener2D : public Node2D {
    GDCLASS(FmodListener2D, Node2D);
};

class FmodListener3D : public Node3D {
    GDCLASS(FmodListener3D, Node3D);
};

void initialize_fmod_compat() {
    ClassDB::register_class<FmodPerformanceData>();
    ClassDB::register_class<FmodBus>();
    ClassDB::register_class<FmodParameterDescription>();
    ClassDB::register_class<FmodBank>();
    ClassDB::register_class<FmodEventDescription>();
    ClassDB::register_class<FmodEvent>();
    ClassDB::register_abstract_class<FmodServer>();
    ClassDB::register_class<FmodBankLoader>();
    ClassDB::register_class<FmodEventEmitter2D>();
    ClassDB::register_class<FmodEventEmitter3D>();
    ClassDB::register_class<FmodListener2D>();
    ClassDB::register_class<FmodListener3D>();
    memnew(FmodServer);
    Engine::Singleton singleton;
    singleton.name = "FmodServer";
    singleton.ptr = FmodServer::singleton;
    singleton.class_name = "FmodServer";
    Engine::get_singleton()->add_singleton(singleton);
}

void uninitialize_fmod_compat() {
    if (FmodServer::singleton) {
        Engine::get_singleton()->remove_singleton("FmodServer");
        memdelete(FmodServer::singleton);
    }
}
