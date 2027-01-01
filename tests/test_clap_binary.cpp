#include <clap/clap.h>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef TONETRACE_EXPECTED_VERSION
#error TONETRACE_EXPECTED_VERSION must be supplied by CMake from TONETRACE_VERSION
#endif

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
#ifdef _WIN32
using Library = HMODULE;
Library openLibrary(const std::string& path) { return LoadLibraryA(path.c_str()); }
void* findSymbol(Library library, const char* name) { return reinterpret_cast<void*>(GetProcAddress(library, name)); }
void closeLibrary(Library library) { FreeLibrary(library); }
#else
using Library = void*;
// A macOS CLAP is a bundle; its executable shares the bundle's base name.
Library openLibrary(const std::string& path) {
    auto binary = path;
#ifdef __APPLE__
    const auto slash = path.find_last_of('/');
    auto name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    if (const auto dot = name.rfind(".clap"); dot != std::string::npos) name.erase(dot);
    binary = path + "/Contents/MacOS/" + name;
#endif
    return dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
}
void* findSymbol(Library library, const char* name) { return dlsym(library, name); }
void closeLibrary(Library library) { dlclose(library); }
#endif

struct HostData { int restarts = 0, rescans = 0; bool audio = false; std::atomic<bool> callback {false}; };
HostData& data(const clap_host_t* h) { return *static_cast<HostData*>(h->host_data); }
bool CLAP_ABI mainThread(const clap_host_t*) { return true; }
bool CLAP_ABI audioThread(const clap_host_t* h) { return data(h).audio; }
const clap_host_thread_check_t threadCheck {mainThread, audioThread};
void CLAP_ABI rescan(const clap_host_t* host, clap_param_rescan_flags flags) {
    if (flags & CLAP_PARAM_RESCAN_ALL) ++data(host).rescans;
}
void CLAP_ABI clear(const clap_host_t*, clap_id, clap_param_clear_flags) {}
void CLAP_ABI flush(const clap_host_t*) {}
const clap_host_params_t hostParams {rescan, clear, flush};
const void* CLAP_ABI extension(const clap_host_t*, const char* id) {
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &hostParams;
    return std::strcmp(id, CLAP_EXT_THREAD_CHECK) == 0 ? &threadCheck : nullptr;
}
void CLAP_ABI request(const clap_host_t* host) { ++data(host).restarts; }
void CLAP_ABI callback(const clap_host_t* h) { data(h).callback.store(true); }
uint32_t CLAP_ABI emptySize(const clap_input_events_t*) { return 0; }
const clap_event_header_t* CLAP_ABI emptyGet(const clap_input_events_t*, uint32_t) { return nullptr; }
bool CLAP_ABI push(const clap_output_events_t*, const clap_event_header_t*) { return true; }
const clap_input_events_t noEvents {nullptr, emptySize, emptyGet};
const clap_output_events_t outputEvents {nullptr, push};

struct Instance {
    const clap_plugin_t* p;
    HostData& host;
    bool active = false, processing = false;
    ~Instance() {
        if (processing) { host.audio = true; p->stop_processing(p); host.audio = false; }
        if (active) p->deactivate(p);
        if (p) p->destroy(p);
    }
};

void drain(Instance& i) {
    if (i.host.callback.exchange(false)) i.p->on_main_thread(i.p);
#ifdef _WIN32
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
#endif
}

void parameter(Instance& i, const clap_plugin_params_t* params, clap_id id, double value) {
    clap_event_param_value_t e {};
    e.header.size = sizeof(e); e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e.header.type = CLAP_EVENT_PARAM_VALUE; e.param_id = id; e.value = value;
    e.note_id = -1; e.port_index = -1; e.channel = -1; e.key = -1;
    clap_input_events_t input {&e,
        [](const clap_input_events_t*) -> uint32_t { return 1; },
        [](const clap_input_events_t* events, uint32_t index) -> const clap_event_header_t* {
            return index == 0 ? &static_cast<const clap_event_param_value_t*>(events->ctx)->header : nullptr;
        }};
    params->flush(i.p, &input, &outputEvents);
}

struct State { std::vector<char> bytes; size_t position = 0; };
int64_t CLAP_ABI writeState(const clap_ostream_t* s, const void* buffer, uint64_t size) {
    auto& state = *static_cast<State*>(s->ctx);
    const auto n = static_cast<size_t>(std::min<uint64_t>(size, 37));
    const auto* begin = static_cast<const char*>(buffer);
    state.bytes.insert(state.bytes.end(), begin, begin + n); return static_cast<int64_t>(n);
}
int64_t CLAP_ABI readState(const clap_istream_t* s, void* buffer, uint64_t size) {
    auto& state = *static_cast<State*>(s->ctx);
    const auto n = std::min({static_cast<size_t>(size), size_t(29), state.bytes.size() - state.position});
    std::memcpy(buffer, state.bytes.data() + state.position, n); state.position += n;
    return static_cast<int64_t>(n);
}
} // namespace

int main(int argc, char** argv) {
    Library library = nullptr;
    const clap_plugin_entry_t* entry = nullptr;
    bool initialized = false;
    try {
        require(argc == 2, "supply the CLAP binary path");
        library = openLibrary(argv[1]);
        require(library != nullptr, "could not open CLAP library");
        entry = reinterpret_cast<const clap_plugin_entry_t*>(findSymbol(library, "clap_entry"));
        require(entry != nullptr, "clap_entry symbol missing");
        require(entry->clap_version.major >= 1, "unsupported CLAP ABI");
        initialized = entry->init(argv[1]);
        require(initialized, "entry init failed");

        const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
        require(factory != nullptr, "plugin factory missing");
        require(factory->get_plugin_count(factory) == 1, "expected exactly 1 plug-in");

        const auto* desc = factory->get_plugin_descriptor(factory, 0);
        require(desc != nullptr, "descriptor missing");
        require(std::strcmp(desc->id, "com.lanesaudio.tonetrace-eq") == 0, "wrong plug-in ID");
        require(std::strcmp(desc->name, "Tone Trace EQ") == 0, "wrong plug-in name");
        require(std::strcmp(desc->vendor, "Lanes Audio") == 0, "wrong vendor");
        require(std::strcmp(desc->version, TONETRACE_EXPECTED_VERSION) == 0, "wrong plug-in version");

        HostData hostData {};
        clap_host_t host {
            CLAP_VERSION,
            &hostData,
            "ToneTraceValidationHost",
            "Lanes Audio",
            "https://lanesaudio.com",
            TONETRACE_EXPECTED_VERSION,
            extension,
            request,
            callback
        };

        State saved;
        std::array<std::vector<float>, 3> realtimeOutput;
        for (int pass = 0; pass < 18; ++pass) {
            Instance instance {factory->create_plugin(factory, &host, desc->id), hostData};
            require(instance.p != nullptr, "create_plugin failed");
            require(instance.p->init(instance.p), "plugin init failed");
            drain(instance);

            const auto* ports = static_cast<const clap_plugin_audio_ports_t*>(instance.p->get_extension(instance.p, CLAP_EXT_AUDIO_PORTS));
            require(ports && ports->count(instance.p, true) == 1 && ports->count(instance.p, false) == 1, "expected 1 in/out audio port");
            clap_audio_port_info_t inInfo {}, outInfo {};
            require(ports->get(instance.p, 0, true, &inInfo) && inInfo.channel_count == 2, "stereo in missing");
            require(ports->get(instance.p, 0, false, &outInfo) && outInfo.channel_count == 2, "stereo out missing");

            const auto* params = static_cast<const clap_plugin_params_t*>(instance.p->get_extension(instance.p, CLAP_EXT_PARAMS));
            const auto* state = static_cast<const clap_plugin_state_t*>(instance.p->get_extension(instance.p, CLAP_EXT_STATE));
            require(params != nullptr && state != nullptr, "params or state extension missing");

            const auto paramCount = params->count(instance.p);
            require(paramCount == 43, "unexpected parameter count");
            constexpr clap_id correction[] = {160,170,120,130,140,150,190,180,280,270,260};
            clap_id gainId = CLAP_INVALID_ID;
            clap_id strengthId = CLAP_INVALID_ID;
            clap_id bypassId = CLAP_INVALID_ID;

            for (uint32_t i = 0; i < paramCount; ++i) {
                clap_param_info_t info {};
                require(params->get_info(instance.p, i, &info), "param info failed");
                const bool band = i >= 11 && i < 41;
                const auto expected = i < 11 ? correction[i] : band ? 1001 + i - 11 : i == 41 ? 240u : 250u;
                require(info.id == expected, "CLAP parameter ID/order changed");
                require(!(info.flags & CLAP_PARAM_IS_HIDDEN), "inactive band enumerated");
                if (band) {
                    require(info.min_value == -60 && info.max_value == 60, "incorrect manual range");
                    const auto prefix = "Band " + std::to_string(i - 10) + " gain, ";
                    require(std::string(info.name).find(prefix) == 0 && std::strstr(info.name, "Hz"),
                            "CLAP band gain label");
                }
                require((info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0, "CLAP automation flag");
                const auto first = band ? (i - 11) / 10 * 10 + 1 : 0;
                const std::string group = i < 11 ? "Correction" : band
                    ? "Bands " + std::to_string(first) + "-" + std::to_string(first + 9) : "Options";
                require(group == info.module, "CLAP parameter group");
                if (info.id == 250)
                    require(info.min_value == -60 && info.max_value == -6 && std::abs(info.default_value + 12) < 0.001,
                            "CLAP tone level range or default");
                if (info.id == 260) require(info.flags & CLAP_PARAM_IS_BYPASS, "missing host bypass");
                if (info.id == 280)
                    require(info.min_value == 0 && info.max_value == 1 && info.default_value == 1
                            && (info.flags & CLAP_PARAM_IS_STEPPED), "invalid guard enable parameter");
                if (std::strcmp(info.name, "Correction Gain") == 0) gainId = info.id;
                if (std::strcmp(info.name, "Correction Strength") == 0) strengthId = info.id;
                if (std::strcmp(info.name, "Bypass") == 0) bypassId = info.id;

                double val = 0.0; char text[256] {};
                require(params->get_value(instance.p, info.id, &val), "get_value failed");
                require(val >= info.min_value && val <= info.max_value, "value outside declared range");
                require(params->value_to_text(instance.p, info.id, val, text, sizeof(text)) && text[0], "value_to_text failed");
            }

            require(gainId != CLAP_INVALID_ID, "Correction Gain parameter missing");
            require(strengthId != CLAP_INVALID_ID, "Correction Strength parameter missing");
            require(bypassId != CLAP_INVALID_ID, "Bypass parameter missing");

            if (pass == 0) {
                parameter(instance, params, 130, 31.0);
                clap_param_info_t band {};
                require(params->get_info(instance.p, 41, &band) && band.id == 1031
                        && !(band.flags & CLAP_PARAM_IS_HIDDEN), "CLAP resolution did not reveal band");
                require(std::string(band.module) == "Bands 31-31", "wrong partial page title");
                parameter(instance, params, 130, 30.0);
                require(params->count(instance.p) == 43 && params->get_info(instance.p, 41, &band)
                        && band.id == 240, "Options did not follow last active band");
                parameter(instance, params, 130, 60.0);
                require(params->count(instance.p) == 73 && params->get_info(instance.p, 61, &band)
                        && band.id == 1051 && std::strstr(band.name, "Band 51 gain, ") && std::strstr(band.name, "Hz"), "missing Band 51 frequency");
                parameter(instance, params, 130, 30.0);
                parameter(instance, params, 1024, -3.141);
                parameter(instance, params, 280, 0.0);
                parameter(instance, params, gainId, 3.0);
                parameter(instance, params, strengthId, 0.5);
                parameter(instance, params, bypassId, 1.0);
                clap_ostream_t output {&saved, writeState};
                require(state->save(instance.p, &output) && !saved.bytes.empty(), "state save failed");
            } else {
                saved.position = 0; clap_istream_t input {&saved, readState};
                require(state->load(instance.p, &input), "state load failed");
                double val = 0.0;
                require(params->get_value(instance.p, 1024, &val) && std::abs(val + 3.141) < 0.0005,
                        "immediate band save and restore lost the last host write");
                require(params->get_value(instance.p, 280, &val) && val == 0.0, "CLAP guard off lost on restore");
                require(params->get_value(instance.p, gainId, &val) && std::abs(val - 3.0) < 0.05, "state restore gain mismatch");
                require(params->get_value(instance.p, strengthId, &val) && std::abs(val - 0.5) < 0.05, "state restore strength mismatch");
                require(params->get_value(instance.p, bypassId, &val) && std::abs(val - 1.0) < 0.05, "state restore bypass mismatch");
            }

            // Exercise bypass and the wet path at each rate in both modes.
            const bool wet = pass >= 12;
            if (wet) parameter(instance, params, bypassId, 0.0);
            const auto* render = static_cast<const clap_plugin_render_t*>(
                instance.p->get_extension(instance.p, CLAP_EXT_RENDER));
            const bool offline = wet ? pass >= 15 : (pass % 2) != 0;
            require(render && render->set(instance.p, offline ? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME),
                    "CLAP render mode rejected");
            const double rate = std::array<double, 3>{44100.0, 48000.0, 96000.0}[pass % 3];
            instance.active = instance.p->activate(instance.p, rate, 1, 512);
            require(instance.active, "CLAP activation failed");
            hostData.audio = true;
            instance.processing = instance.p->start_processing(instance.p);
            require(instance.processing, "CLAP start_processing failed");

            std::array<float, 512> inL {}, inR {}, outL {}, outR {};
            float* inputs[] {inL.data(), inR.data()}; float* outputs[] {outL.data(), outR.data()};
            clap_audio_buffer_t inputBuf {}; inputBuf.data32 = inputs; inputBuf.channel_count = 2;
            clap_audio_buffer_t outputBuf {}; outputBuf.data32 = outputs; outputBuf.channel_count = 2;

            int64_t clock = 0;
            for (uint32_t frames : {1u, 17u, 64u, 511u, 512u, 512u}) {
                inL.fill(0); inR.fill(0); outL.fill(0); outR.fill(0);
                if (clock == 0) inL[0] = inR[0] = 0.5f;
                clap_process_t proc {};
                proc.steady_time = clock; proc.frames_count = frames;
                proc.audio_inputs = &inputBuf; proc.audio_outputs = &outputBuf;
                proc.audio_inputs_count = proc.audio_outputs_count = 1;
                proc.in_events = &noEvents; proc.out_events = &outputEvents;
                require(instance.p->process(instance.p, &proc) != CLAP_PROCESS_ERROR, "CLAP process failed");
                for (uint32_t n = 0; n < frames; ++n) {
                    if (!wet) {
                        require(outL[n] == inL[n] && outR[n] == inR[n],
                                "restored bypass did not preserve dry audio");
                        continue;
                    }
                    require(std::isfinite(outL[n]) && outL[n] == outR[n], "invalid stereo wet output");
                    auto& reference = realtimeOutput[pass % 3];
                    if (offline)
                        require(std::abs(reference.at(clock + n) - outL[n]) < 1.0e-5f,
                                "offline EQ differs from realtime");
                    else
                        reference.push_back(outL[n]);
                }
                clock += frames;
            }

            if (wet)
                require(std::abs(realtimeOutput[pass % 3].front() - 0.5f) > 0.01f,
                        "wet comparison ran in bypass");
            if (wet && offline) {
                // A wrapper that reads a stale value of zero will discard the
                // return point. No UI dispatch occurs between audio blocks.
                for (double db : {-12.0, 0.0}) {
                    clap_event_param_value_t event {};
                    event.header.size = sizeof(event);
                    event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    event.header.type = CLAP_EVENT_PARAM_VALUE;
                    event.param_id = 1017;
                    event.value = db;
                    event.note_id = event.port_index = event.channel = event.key = -1;
                    const clap_input_events_t events {&event,
                        [](const clap_input_events_t*) -> uint32_t { return 1; },
                        [](const clap_input_events_t* list, uint32_t) {
                            return &static_cast<const clap_event_param_value_t*>(list->ctx)->header;
                        }};
                    clap_process_t proc {};
                    proc.frames_count = 512;
                    proc.audio_inputs = &inputBuf; proc.audio_outputs = &outputBuf;
                    proc.audio_inputs_count = proc.audio_outputs_count = 1;
                    proc.out_events = &outputEvents;
                    for (int block = 0; block < 48; ++block) {
                        proc.in_events = block == 0 ? &events : &noEvents;
                        proc.steady_time = clock;
                        clock += proc.frames_count;
                        require(instance.p->process(instance.p, &proc) != CLAP_PROCESS_ERROR,
                                "CLAP automated render failed");
                    }
                    double actual = 0;
                    require(params->get_value(instance.p, 1017, &actual) && std::abs(actual - db) < 0.001,
                            "offline band value stale after CLAP event");
                }
            }
            instance.p->stop_processing(instance.p); instance.processing = false; hostData.audio = false;
            const int previousScans = hostData.rescans;
            if (pass == 0) {
                const int previousRestarts = hostData.restarts;
                hostData.audio = true;
                parameter(instance, params, 130, 60.0);
                hostData.audio = false;
#ifdef _WIN32
                for (int attempt = 0; attempt < 100 && hostData.restarts == previousRestarts; ++attempt) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    drain(instance);
                }
                require(hostData.restarts == previousRestarts + 1, "missing CLAP restart request");
#endif
                require(params->count(instance.p) == 43 && hostData.rescans == previousScans,
                        "CLAP parameter bank changed before deactivation");
            }
            instance.p->deactivate(instance.p); instance.active = false; drain(instance);
            if (pass == 0) {
                require(params->count(instance.p) == 73 && hostData.rescans == previousScans + 1,
                        "CLAP rescan did not publish the new bank");
                parameter(instance, params, 1060, -80);
                double db = 0;
                require(params->get_value(instance.p, 1060, &db) && std::abs(db + 60) < 0.0005,
                        "CLAP retained an out-of-range cut");
            }
        }

        entry->deinit(); initialized = false; closeLibrary(library); library = nullptr;
        std::cout << "PASS: CLAP binary metadata, ranges, state with partial I/O, 18 realtime/offline lifecycles, dry bypass, wet parity, variable blocks, 44.1/48/96 kHz audio\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        if (initialized) entry->deinit();
        if (library) closeLibrary(library);
        return 1;
    }
}
