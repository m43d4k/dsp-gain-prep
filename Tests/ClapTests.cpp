#include <clap/clap.h>
#include <clap/ext/audio-ports-config.h>
#include <clap/ext/params.h>
#include <clap/ext/remote-controls.h>
#include <CoreFoundation/CoreFoundation.h>

#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <dlfcn.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

struct Host
{
    std::atomic<bool> callback { false };
    clap_host_t api {};
    Host()
    {
        api.clap_version = CLAP_VERSION;
        api.host_data = this;
        api.name = "GainPrep CLAP tests";
        api.vendor = "GainPrep";
        api.url = "https://example.invalid";
        api.version = "1";
        api.get_extension = [](const clap_host_t*, const char*) -> const void* { return nullptr; };
        api.request_restart = [](const clap_host_t*) {};
        api.request_process = [](const clap_host_t*) {};
        api.request_callback = [](const clap_host_t* host) {
            static_cast<Host*>(host->host_data)->callback.store(true);
        };
    }
};

struct Events
{
    std::vector<clap_event_param_value_t> values;
    clap_input_events_t input {};
    clap_output_events_t output {};
    Events()
    {
        input.ctx = this;
        input.size = [](const clap_input_events_t* events) {
            return static_cast<uint32_t>(static_cast<Events*>(events->ctx)->values.size());
        };
        input.get = [](const clap_input_events_t* events, uint32_t index) -> const clap_event_header_t* {
            return &static_cast<Events*>(events->ctx)->values.at(index).header;
        };
        output.ctx = this;
        output.try_push = [](const clap_output_events_t* events, const clap_event_header_t* event) {
            if (event->space_id == CLAP_CORE_EVENT_SPACE_ID && event->type == CLAP_EVENT_PARAM_VALUE)
                static_cast<Events*>(events->ctx)->values.push_back(*reinterpret_cast<const clap_event_param_value_t*>(event));
            return true;
        };
    }
    void set(clap_id id, double value)
    {
        clap_event_param_value_t event {};
        event.header.size = sizeof(event);
        event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        event.header.type = CLAP_EVENT_PARAM_VALUE;
        event.param_id = id;
        event.note_id = -1;
        event.port_index = event.channel = event.key = -1;
        event.value = value;
        values.push_back(event);
    }
};
}

int main(int argc, char** argv)
{
    try
    {
        require(argc == 2, "Pass the CLAP binary path");
        void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        require(library != nullptr, "Could not load CLAP binary");
        auto* entry = static_cast<const clap_plugin_entry_t*>(dlsym(library, "clap_entry"));
        require(entry && entry->init(argv[1]), "CLAP entry initialization failed");
        auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
        require(factory && factory->get_plugin_count(factory) == 1, "Expected one plugin");
        Host host;
        const auto* descriptor = factory->get_plugin_descriptor(factory, 0);
        const auto* plugin = factory->create_plugin(factory, &host.api, descriptor->id);
        require(plugin && plugin->init(plugin), "Plugin initialization failed");
        auto* params = static_cast<const clap_plugin_params_t*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));
        require(params, "Parameters extension missing");
        clap_param_info_t gain {}, target {}, measure {};
        for (uint32_t index = 0; index < params->count(plugin); ++index)
        {
            clap_param_info_t info {};
            require(params->get_info(plugin, index, &info), "Parameter scan failed");
            if (std::string(info.name) == "Gain") gain = info;
            if (std::string(info.name).find("Target") != std::string::npos) target = info;
            if (std::string(info.name) == "Measure") measure = info;
        }
        require(std::string(gain.name) == "Gain" && gain.min_value == -100 && gain.max_value == 36, "Gain range mismatch");
        require(target.name[0] && target.min_value == 0 && target.max_value == 4 && (target.flags & CLAP_PARAM_IS_STEPPED), "Target must be a five-step parameter");
        require(std::string(measure.name) == "Measure" && measure.min_value == 0 && measure.max_value == 1 && (measure.flags & CLAP_PARAM_IS_STEPPED), "Measure must be boolean");
        auto* remote = static_cast<const clap_plugin_remote_controls_t*>(plugin->get_extension(plugin, CLAP_EXT_REMOTE_CONTROLS));
        clap_remote_controls_page_t page {};
        require(remote && remote->count(plugin) >= 1 && remote->get(plugin, 0, &page), "Remote Controls page missing");
        require(page.param_ids[0] == gain.id && page.param_ids[1] == target.id && page.param_ids[2] == measure.id, "Remote Controls order mismatch");
        auto* configs = static_cast<const clap_plugin_audio_ports_config_t*>(plugin->get_extension(plugin, CLAP_EXT_AUDIO_PORTS_CONFIG));
        require(configs, "Audio port configurations missing");
        std::array<clap_id, 2> configIDs { CLAP_INVALID_ID, CLAP_INVALID_ID };
        for (uint32_t index = 0; index < configs->count(plugin); ++index)
        {
            clap_audio_ports_config_t config {};
            require(configs->get(plugin, index, &config), "Configuration scan failed");
            if (config.main_input_channel_count >= 1 && config.main_input_channel_count <= 2
                && config.main_input_channel_count == config.main_output_channel_count)
                configIDs[config.main_input_channel_count - 1] = config.id;
        }
        for (int channels = 1; channels <= 2; ++channels)
        {
            require(configIDs[channels - 1] != CLAP_INVALID_ID && configs->select(plugin, configIDs[channels - 1]), "Mono/stereo configuration unsupported");
            require(plugin->activate(plugin, 48000, 1, 512), "Activation failed");
            require(plugin->start_processing(plugin), "Processing start failed");
            std::array<std::array<float, 512>, 2> audio {}, result {};
            std::array<float*, 2> inputs { audio[0].data(), audio[1].data() };
            std::array<float*, 2> outputs { result[0].data(), result[1].data() };
            clap_audio_buffer_t input {}, output {};
            input.data32 = inputs.data(); input.channel_count = channels;
            output.data32 = outputs.data(); output.channel_count = channels;
            Events in, out;
            clap_event_transport_t transport {};
            transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            transport.tempo = 120;
            transport.tsig_num = transport.tsig_denom = 4;
            clap_process_t process {};
            process.frames_count = 512;
            process.audio_inputs = &input;
            process.audio_outputs = &output;
            process.audio_inputs_count = process.audio_outputs_count = 1;
            process.in_events = &in.input;
            process.out_events = &out.output;
            process.transport = channels == 2 ? &transport : nullptr;
            auto runBlock = [&] {
                out.values.clear();
                require(plugin->process(plugin, &process) != CLAP_PROCESS_ERROR, "Processing failed");
                in.values.clear();
                process.steady_time += 512;
            };
            auto read = [&](clap_id id) {
                double value = 0;
                require(params->get_value(plugin, id, &value), "Parameter read failed");
                return value;
            };
            in.set(gain.id, 3.5);
            in.set(measure.id, 1);
            runBlock();
            in.set(measure.id, 0);
            runBlock();
            require(read(measure.id) == 0 && std::abs(read(gain.id) - 3.5) < 0.001, "Cancel changed gain");

            in.set(measure.id, 1);
            for (int block = 0; block < 500; ++block)
                runBlock();
            require(read(measure.id) == 0 && std::abs(read(gain.id) - 3.5) < 0.001, "Silence changed gain");
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
            runBlock();
            in.set(gain.id, 0);
            in.set(target.id, 2);
            in.set(measure.id, 1);
            bool gainNotified = false, measureNotified = false;
            const int duration = channels == 2 ? 206400 : 254400;
            for (int block = 0; block < duration / 512 + 10; ++block)
            {
                if (block == 100)
                {
                    transport.tempo = 160;
                    in.set(target.id, 4);
                }
                for (int sample = 0; sample < 512; ++sample)
                {
                    const auto phase = 2.0 * std::numbers::pi * (block * 512 + sample) / 48.0;
                    audio[0][sample] = audio[1][sample] = static_cast<float>(std::pow(10.0, -1.5) * std::sin(phase));
                }
                runBlock();
                require(read(measure.id) == ((block + 1) * 512 < duration ? 1 : 0), "Unexpected measure duration");
                for (const auto& event : out.values)
                {
                    gainNotified |= event.param_id == gain.id && std::abs(event.value - 12) < 0.02;
                    measureNotified |= event.param_id == measure.id && event.value == 0;
                }
                if (block == duration / 512)
                    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.08, false);
                if (host.callback.exchange(false)) plugin->on_main_thread(plugin);
            }
            require(std::abs(read(gain.id) - 12) < 0.02, "GUI-free gain calculation failed");
            require(std::abs(result[0][12] - audio[0][12] * std::pow(10., 0.6)) < 0.00001, "Gain not applied");
            require(gainNotified && measureNotified, "Automatic parameter changes were not reported to host");
            plugin->stop_processing(plugin);
            plugin->deactivate(plugin);
        }
        plugin->destroy(plugin);
        entry->deinit();
        dlclose(library);
        std::cout << "CLAP metadata, remote controls, layouts and GUI-free measurement passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
