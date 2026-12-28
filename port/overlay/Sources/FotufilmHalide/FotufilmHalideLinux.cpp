// MSVC's standard library does not pull <string_view>, <algorithm> or <utility> in through the
// headers that use them the way the Unix ones do, and Halide's runtime headers rely on that.
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

// The Linux desktop's ahead-of-time kernels (tools/generate-halide-aot-linux.sh): the desktop
// graph compiled twice, for CUDA and for Vulkan, behind the CUDA entry points the JIT build offers.
// The device is chosen once, when the app first asks: CUDA where an NVIDIA driver answers, Vulkan
// on any other GPU (a discrete one first), a software Vulkan device when there is no GPU, and
// none otherwise.
// FOTUFILM_GPU_DEVICE=cuda, vulkan or cpu chooses instead.
//
// Android builds the same shim with FOTUFILM_HALIDE_ANDROID_AOT (tools/build-android-engine.sh):
// the Vulkan set alone (tools/generate-halide-aot-android.sh), with no CUDA to try first.
#if defined(FOTUFILM_HALIDE_ANDROID_AOT) && !defined(FOTUFILM_HALIDE_LINUX_AOT)
#define FOTUFILM_HALIDE_LINUX_AOT 1
#endif
#if defined(FOTUFILM_HALIDE_LINUX_AOT)
#if defined(FOTUFILM_HALIDE_ANDROID_AOT) || defined(_WIN32)
// A phone and the Windows port carry the Vulkan set alone; there is no CUDA build to link.
#define FOTUFILM_HALIDE_HAS_CUDA 0
#else
#define FOTUFILM_HALIDE_HAS_CUDA 1
#endif

#include "FotufilmAotFrame.h"
#include "fotufilm_aot_negative_cpu.h"
#include "fotufilm_aot_scan_prepare_cpu.h"
#include "fotufilm_aot_trichromatic_layer_cpu.h"
#include "fotufilm_aot_trichromatic_merge_cpu.h"
#include "FotufilmTrichromaticMeasure.h"
#include "fotufilm_aot_transport_cpu.h"
#include "fotufilm_aot_transport_scene_cpu.h"
#include "fotufilm_aot_transport_domain_cpu.h"
#include "TransportFrameAot.h"
#include "FotufilmTransport.h"
#include <HalideBuffer.h>
#if FOTUFILM_HALIDE_HAS_CUDA
#include <HalideRuntimeCuda.h>
#endif
#include <HalideRuntimeVulkan.h>

#if defined(FOTUFILM_HALIDE_WINDOWS_CPU)
// The CPU fallback's kernels (tools/generate-halide-cpu-windows.ps1): the reference CPU pipeline
// compiled for this machine, so a host with no Vulkan device develops instead of refusing to
// start. Their schedules, and the order of their arguments, are the browser's CPU fallback's
// (web/engine/fotufilm_wasm_cpu.cpp).
#include "develop_flexible.h"
#include "develop_flexible_annular.h"
#include "plain_float.h"
#include "print_0.h"
#include "print_1.h"
#include "print_2.h"
#include "print_3.h"
#endif

#include "FotufilmHalide.h"
#include "FotufilmNegativeScan.h"
#include "FotufilmResolvedFrameParams.h"
#include "Pipeline/FilmTileStore.h"

#if defined(_WIN32)
// The Windows desktop builds this same shim: the graph behind the CUDA entry points the JIT build
// offers, with Vulkan as its only device. Only the loader and the environment differ.
#define NOMINMAX
#include <windows.h>

namespace {
inline void *open_library(const char *name) {
    // The Unix build names the loader; Windows ships it with the driver.
    return LoadLibraryA(std::strcmp(name, "libvulkan.so.1") == 0 ? "vulkan-1.dll" : name);
}
inline void *library_symbol(void *library, const char *name) {
    return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(library), name));
}
inline int set_environment(const char *name, const char *value, int overwrite) {
    if (!overwrite && std::getenv(name)) return 0;
    return _putenv_s(name, value);
}
}  // namespace
#define dlopen(name, flags) open_library(name)
#define dlsym(handle, name) library_symbol(handle, name)
#define dlclose(handle) FreeLibrary(static_cast<HMODULE>(handle))
#define RTLD_NOW 0
#define RTLD_LOCAL 0
#define setenv(name, value, overwrite) set_environment(name, value, overwrite)
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

using Halide::Runtime::Buffer;
using fotufilm::aot::AotVariant;
using fotufilm::aot::FrameFunction;

#if FOTUFILM_HALIDE_HAS_CUDA
#define FOTUFILM_AOT_DECLARE(variant_name, variant_mask)                                   \
    extern "C" int fotufilm_aot_cuda_##variant_name(FOTUFILM_AOT_FRAME_SIGNATURE);        \
    extern "C" int fotufilm_aot_vulkan_##variant_name(FOTUFILM_AOT_FRAME_SIGNATURE);
#else
#define FOTUFILM_AOT_DECLARE(variant_name, variant_mask)                                   \
    extern "C" int fotufilm_aot_vulkan_##variant_name(FOTUFILM_AOT_FRAME_SIGNATURE);
#endif
FOTUFILM_AOT_VARIANTS(FOTUFILM_AOT_DECLARE)
#undef FOTUFILM_AOT_DECLARE

// Halide's Vulkan runtime defines this, as its CUDA one does; only the CUDA header declares it.
extern "C" int halide_vulkan_release_unused_device_allocations(void *user_context);

namespace {

constexpr int kLutDimension = 33;
constexpr int kLutValueCount = kLutDimension * kLutDimension * kLutDimension * 4;
/// The Vulkan graph reads its tables padded to this many entries (kLutVulkanPaddedCount).
constexpr int kLutVulkanPaddedCount = 147456;

enum Device : int32_t { kNone = 0, kCuda = 1, kVulkan = 2 };

#if FOTUFILM_HALIDE_HAS_CUDA
const AotVariant kCudaVariants[] = {
#define FOTUFILM_AOT_ENTRY(variant_name, variant_mask) \
    {(variant_mask), fotufilm_aot_cuda_##variant_name, #variant_name},
    FOTUFILM_AOT_VARIANTS(FOTUFILM_AOT_ENTRY)
#undef FOTUFILM_AOT_ENTRY
};
#endif
const AotVariant kVulkanVariants[] = {
#define FOTUFILM_AOT_ENTRY(variant_name, variant_mask) \
    {(variant_mask), fotufilm_aot_vulkan_##variant_name, #variant_name},
    FOTUFILM_AOT_VARIANTS(FOTUFILM_AOT_ENTRY)
#undef FOTUFILM_AOT_ENTRY
};

// Kernels report a failure and return its code; Halide's default handler would abort the app
// before the engine could fall back to the CPU.
void configure_error_handler() {
    static const auto previous = halide_set_error_handler([](void *, const char *message) {
        std::fprintf(stderr, "Fotufilm Halide Linux runtime error: %s\n", message);
    });
    (void)previous;
}

const halide_device_interface_t *interface_for(Device device) {
#if FOTUFILM_HALIDE_HAS_CUDA
    return device == kCuda ? halide_cuda_device_interface() : halide_vulkan_device_interface();
#else
    (void)device;
    return halide_vulkan_device_interface();
#endif
}

/// Whether the device takes a buffer: its driver loads, a device answers, and memory moves.
bool answers(Device device) {
    Buffer<float> probe(16);
    probe.fill(0.0f);
    probe.set_host_dirty();
    if (probe.copy_to_device(interface_for(device)) != 0) return false;
    probe.device_free();
    return true;
}

/// Which kind of Vulkan device to develop on, for Halide's runtime (HL_VK_DEVICE_TYPE): a discrete
/// GPU over an integrated one, as a laptop with both wants, and a software device (Mesa's
/// lavapipe) only when there is no GPU at all. Halide alone takes the first GPU it enumerates and
/// never a software one. Read through the loader directly, with only the fields it needs.
const char *preferred_vulkan_device_type() {
#if defined(FOTUFILM_HALIDE_ANDROID_AOT)
    // A phone has the one GPU.
    return nullptr;
#endif
    void *loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!loader) return nullptr;
    struct ApplicationInfo {
        int32_t type; const void *next; const char *name; uint32_t version;
        const char *engine; uint32_t engine_version; uint32_t api;
    };
    struct InstanceInfo {
        int32_t type; const void *next; uint32_t flags; const ApplicationInfo *application;
        uint32_t layers; const char *const *layer_names; uint32_t extensions;
        const char *const *extension_names;
    };
    using Create = int32_t (*)(const InstanceInfo *, const void *, void **);
    using Enumerate = int32_t (*)(void *, uint32_t *, void **);
    using Properties = void (*)(void *, void *);
    using Destroy = void (*)(void *, const void *);
    auto create = reinterpret_cast<Create>(dlsym(loader, "vkCreateInstance"));
    auto enumerate = reinterpret_cast<Enumerate>(dlsym(loader, "vkEnumeratePhysicalDevices"));
    auto properties = reinterpret_cast<Properties>(dlsym(loader, "vkGetPhysicalDeviceProperties"));
    auto destroy = reinterpret_cast<Destroy>(dlsym(loader, "vkDestroyInstance"));
    const char *type = nullptr;
    void *instance = nullptr;
    const ApplicationInfo application{0, nullptr, "Fotufilm", 1, "Fotufilm", 1, (1u << 22) | (2u << 12)};
    const InstanceInfo info{1, nullptr, 0, &application, 0, nullptr, 0, nullptr};
    if (create && enumerate && properties && destroy && create(&info, nullptr, &instance) == 0) {
        void *devices[16];
        uint32_t count = 16;
        if (enumerate(instance, &count, devices) >= 0) {
            bool discrete = false, integrated = false, software = false;
            for (uint32_t index = 0; index < count; ++index) {
                // VkPhysicalDeviceProperties: four uint32_t, then deviceType.
                alignas(8) unsigned char device[4096];
                properties(devices[index], device);
                int32_t kind;
                std::memcpy(&kind, device + 16, sizeof(kind));
                discrete |= kind == 2;
                integrated |= kind == 1;
                software |= kind == 4;
            }
            type = discrete ? "discrete-gpu" : integrated ? "integrated-gpu" : software ? "cpu" : nullptr;
        }
        destroy(instance, nullptr);
    }
    dlclose(loader);
    return type;
}

void release_device();

Device pick_device() {
    configure_error_handler();
    const char *setting = std::getenv("FOTUFILM_GPU_DEVICE");
    const std::string wanted = setting ? setting : "";
    if (wanted == "cpu") return kNone;
#if FOTUFILM_HALIDE_HAS_CUDA
    if (wanted == "cuda") return answers(kCuda) ? kCuda : kNone;
    if (wanted != "vulkan" && answers(kCuda)) return kCuda;
#endif
    if (!std::getenv("HL_VK_DEVICE_TYPE"))
        if (const char *type = preferred_vulkan_device_type())
            setenv("HL_VK_DEVICE_TYPE", type, 0);
    return answers(kVulkan) ? kVulkan : kNone;
}

Device chosen_device() {
    static const Device device = [] {
        const Device picked = pick_device();
        // Halide's runtime releases its Vulkan device from a library destructor, after the
        // driver may have finalised (NVIDIA's crashes there); exit handlers run before that.
        if (picked == kVulkan) std::atexit(release_device);
        // A frame's intermediates keep their device memory for the next frame of the same size,
        // rather than allocate and free it (a synchronising free on CUDA) every frame.
        if (picked != kNone) halide_reuse_device_allocations(nullptr, true);
        return picked;
    }();
    return device;
}

/// The spectral tables, kept on the device between frames of one film.
struct State {
    std::mutex mutex;
    Buffer<float> exposure, film, paper;
    uint64_t identifier = 0;
    Buffer<float> configuration{FOTUFILM_FRAME_CONFIGURATION_COUNT};
    /// Set once the device is released (explicit shutdown or process exit): a develop still
    /// running (the engine's warm-up) stops rather than use it.
    bool released = false;

    int ensure(Device device, const float *exposure_values, const float *film_values,
               const float *paper_values, int32_t dimension, uint64_t cache_id) {
        if (released || dimension != kLutDimension || !exposure_values || !film_values
            || !paper_values)
            return -1;
        if (identifier == cache_id && exposure.data() != nullptr) return 0;
        const int bound = device == kVulkan ? kLutVulkanPaddedCount : kLutValueCount;
        // Not `interface`: Windows' COM headers define that as a macro.
        const halide_device_interface_t *device_interface = interface_for(device);
        int error = 0;
        for (auto [buffer, values] : {std::pair{&exposure, exposure_values},
                                      std::pair{&film, film_values},
                                      std::pair{&paper, paper_values}}) {
            *buffer = Buffer<float>(bound);
            std::memcpy(buffer->data(), values, kLutValueCount * sizeof(float));
            std::fill(buffer->data() + kLutValueCount, buffer->data() + bound, 0.0f);
            buffer->set_host_dirty();
            if (!error) error = buffer->copy_to_device(device_interface);
        }
        identifier = error ? 0 : cache_id;
        return error;
    }

    /// Frees the device copies; the next ensure uploads the tables again.
    void device_free() {
        for (Buffer<float> *buffer : {&exposure, &film, &paper, &configuration})
            buffer->device_free();
        identifier = 0;
    }
};

/// Never destroyed: a develop on another thread may still hold it while the process exits.
State &state() {
    static State &shared = *new State;
    return shared;
}

using FilmTileStore = fotufilm::BasicFilmTileStore<Buffer<float>>;

FilmTileStore &film_tile_store() {
    static FilmTileStore &store = []() -> FilmTileStore & {
        FilmTileStore &shared = FilmTileStore::shared();
        shared.upload_with([](Buffer<float> &tiles) {
            tiles.set_host_dirty();
            return tiles.copy_to_device(interface_for(chosen_device()));
        });
        return shared;
    }();
    return store;
}

void release_device() {
    const Device device = chosen_device();
    if (device == kNone) return;
    State &cache = state();
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.released) return;
    cache.device_free();
    cache.released = true;
    film_tile_store().device_free();
    halide_device_release(nullptr, interface_for(device));
}

bool valid_flare_mean(const float *configuration, int32_t feature_mask) {
    if ((feature_mask & FOTUFILM_FRAME_DONOR_LAYER) != 0
        && (feature_mask & (FOTUFILM_FRAME_NO_FILM | FOTUFILM_FRAME_DENSITY_IN | FOTUFILM_FRAME_LIGHT_OUT)) == 0) {
        const float count = configuration[FOTUFILM_CONFIG_DONOR_COUNT];
        if (!std::isfinite(count) || count < 0.0f || int32_t(count) > 1) return false;
    }
    if ((feature_mask & FOTUFILM_FRAME_FLARE) == 0) return true;
    if ((feature_mask & FOTUFILM_FRAME_FLARE_MEASURE) != 0) return true;
    for (int channel = 0; channel < 3; ++channel) {
        const float value = configuration[FOTUFILM_CONFIG_FLARE_MEAN + channel];
        if (!std::isfinite(value) || value < 0.0f) return false;
    }
    return true;
}

/// What a develop delivers of the frame it reads: the columns [x, x + columns) and rows
/// [y, y + rows), packed, `channels` floats a pixel (three for a light grid). Bounds inference
/// then takes each pixel outside the window only through the stages a delivered pixel reads it
/// from, and the delivered pixels are the same expressions over the same frame coordinates as a
/// whole frame's.
struct Window {
    int32_t x, columns, y, rows, channels;
};

template <typename Element>
int32_t develop(const Element *input, Element *output, int32_t width, int32_t height,
                int32_t origin_x, int32_t origin_y, const float *configuration,
                const float *exposure_lut, const float *film_output_lut,
                const float *paper_output_lut, int32_t lut_dimension,
                uint64_t spectral_cache_id, int32_t feature_mask, uint32_t seed,
                Window window) {
    const Device device = chosen_device();
    if (device == kNone || !input || !output || !configuration || width <= 0 || height <= 0 ||
        window.x < 0 || window.columns <= 0 || window.x + window.columns > width ||
        window.y < 0 || window.rows <= 0 || window.y + window.rows > height ||
        !valid_flare_mean(configuration, feature_mask))
        return -1;
    const FrameFunction pipeline =
#if FOTUFILM_HALIDE_HAS_CUDA
        device == kCuda
        ? fotufilm::aot::select_variant(kCudaVariants, std::size(kCudaVariants), feature_mask)
#else
        false ? nullptr
#endif
        : fotufilm::aot::select_variant(kVulkanVariants, std::size(kVulkanVariants), feature_mask);
    if (!pipeline) return -3;
    State &cache = state();
    std::lock_guard<std::mutex> lock(cache.mutex);
    const fotufilm::ResolvedFrameParams frame(configuration, width, height, seed,
        (feature_mask & FOTUFILM_FRAME_REVERSAL) != 0, origin_x, origin_y);
    // The frame's buffers live only for one attempt, so a retry starts with none on the device.
    const auto attempt = [&]() -> int {
        int error = cache.ensure(device, exposure_lut, film_output_lut, paper_output_lut,
                                 lut_dimension, spectral_cache_id);
        if (error) return error;
        std::memcpy(cache.configuration.data(), configuration,
                    FOTUFILM_FRAME_CONFIGURATION_COUNT * sizeof(float));
        cache.configuration.set_host_dirty();
        bool film_on = false;
        Buffer<float> film_tiles = film_tile_store().tiles_for(configuration, film_on);
        auto in = Buffer<Element>::make_interleaved(const_cast<Element *>(input), width, height, 4);
        auto out = Buffer<Element>::make_interleaved(output, window.columns, window.rows,
                                                     window.channels);
        if (window.x != 0) out.translate(0, window.x);
        if (window.y != 0) out.translate(1, window.y);
        in.set_host_dirty();
        auto *cfg = cache.configuration.raw_buffer();
        auto *exposure = cache.exposure.raw_buffer();
        auto *film = cache.film.raw_buffer();
        auto *paper = cache.paper.raw_buffer();
        error = pipeline(FOTUFILM_AOT_FRAME_ARGUMENTS(in.raw_buffer(), cfg, exposure, film, paper,
                                                      width, height, frame, seed, origin_x,
                                                      origin_y, feature_mask, configuration,
                                                      film_tiles.raw_buffer(), film_on ? 1 : 0),
                         out.raw_buffer());
        if (!error) error = out.copy_to_host();
        return error;
    };
    int error = attempt();
    if (error == halide_error_code_device_malloc_failed
        || error == halide_error_code_out_of_memory) {
        // Vulkan's allocator keeps blocks for every frame size it has seen, and the long-lived
        // tables and tiles pin blocks among them, so a large frame (an export beside the editor)
        // can find no room: free every device copy and try the frame once more. Each device
        // releases its own: the generic call also opens a Vulkan instance on a CUDA run, which
        // NVIDIA's driver crashes tearing down at exit.
        cache.device_free();
        film_tile_store().device_free();
#if FOTUFILM_HALIDE_HAS_CUDA
        if (device == kCuda) halide_cuda_release_unused_device_allocations(nullptr);
        else
#endif
        halide_vulkan_release_unused_device_allocations(nullptr);
        error = attempt();
    }
    return error;
}

}  // namespace

#if defined(FOTUFILM_HALIDE_WINDOWS_CPU)
// ── The CPU fallback ────────────────────────────────────────────────────────────────────────
// The modules web/engine/fotufilm_wasm_cpu.cpp links for the browser: one develop graph
// carrying the whole stage set behind the configuration's mask, the print stage's four
// reversal/monochrome pairs, and plain_float for Normal, with nothing in the gate.
namespace {

using CpuFilmTileStore = fotufilm::BasicFilmTileStore<Buffer<float>>;

/// The grain tiles the CPU kernels read, in host memory: the device store's upload would reach a
/// device this build may not have.
CpuFilmTileStore &cpu_film_tiles() {
    // Never destroyed: a develop on another thread may still read it while the process exits.
    static CpuFilmTileStore &store = *new CpuFilmTileStore;
    return store;
}

void init_planar(halide_buffer_t *buffer, halide_dimension_t *dims, float *host,
                 int32_t width, int32_t height, int32_t channels) {
    std::memset(buffer, 0, sizeof(*buffer));
    dims[0].min = 0; dims[0].extent = width; dims[0].stride = 1; dims[0].flags = 0;
    dims[1].min = 0; dims[1].extent = height; dims[1].stride = width; dims[1].flags = 0;
    if (channels > 0) {
        dims[2].min = 0; dims[2].extent = channels; dims[2].stride = width * height;
        dims[2].flags = 0;
    }
    buffer->host = reinterpret_cast<uint8_t *>(host);
    buffer->dim = dims;
    buffer->dimensions = channels > 0 ? 3 : 2;
    // Constructed rather than assigned field by field: Halide 22 split the language Type from
    // the ABI halide_type_t, and both versions take this ctor.
    buffer->type = halide_type_t(halide_type_float, 32);
}

void init_flat(halide_buffer_t *buffer, halide_dimension_t *dim, const float *host,
               int32_t count) {
    std::memset(buffer, 0, sizeof(*buffer));
    dim[0].min = 0; dim[0].extent = count; dim[0].stride = 1; dim[0].flags = 0;
    buffer->host = reinterpret_cast<uint8_t *>(const_cast<float *>(host));
    buffer->dim = dim;
    buffer->dimensions = 1;
    buffer->type = halide_type_t(halide_type_float, 32);
}

/// The tiles a frame names, or the one-float stand-in it reads nothing from.
void init_film_tiles(halide_buffer_t *buffer, halide_dimension_t *dims, float *tiles, bool on) {
    static float stand_in = 0.0f;
    const int32_t extents[3] = {on ? CpuFilmTileStore::kEntries : 1,
                                on ? FOTUFILM_FILM_TILE_LEVELS : 1, on ? 3 : 1};
    std::memset(buffer, 0, sizeof(*buffer));
    int32_t stride = 1;
    for (int d = 0; d < 3; ++d) {
        dims[d].min = 0; dims[d].extent = extents[d]; dims[d].stride = stride; dims[d].flags = 0;
        stride *= extents[d];
    }
    buffer->host = reinterpret_cast<uint8_t *>(on ? tiles : &stand_in);
    buffer->dim = dims;
    buffer->dimensions = 3;
    buffer->type = halide_type_t(halide_type_float, 32);
}

int32_t cpu_develop_planes(const float *input_r, const float *input_g, const float *input_b,
                           float *density, int32_t width, int32_t height, int32_t origin_x,
                           int32_t origin_y, const float *configuration,
                           const float *exposure_lut, int32_t feature_mask, uint32_t seed) {
    halide_buffer_t in_r, in_g, in_b, config_buf, exposure_buf, density_buf, film_tiles_buf;
    halide_dimension_t dr[2], dg[2], db[2], cd[1], ed[1], dd[3], ftd[3];
    init_planar(&in_r, dr, const_cast<float *>(input_r), width, height, 0);
    init_planar(&in_g, dg, const_cast<float *>(input_g), width, height, 0);
    init_planar(&in_b, db, const_cast<float *>(input_b), width, height, 0);
    init_planar(&density_buf, dd, density, width, height, 3);
    init_flat(&config_buf, cd, configuration, FOTUFILM_FRAME_CONFIGURATION_COUNT);
    init_flat(&exposure_buf, ed, exposure_lut, kLutValueCount);
    bool film_on = false;
    Buffer<float> tiles = cpu_film_tiles().tiles_for(configuration, film_on);
    init_film_tiles(&film_tiles_buf, ftd, tiles.data(), film_on);

    const fotufilm::ResolvedFrameParams resolved(configuration, width, height, seed,
                                                 (feature_mask & FOTUFILM_FRAME_REVERSAL) != 0,
                                                 origin_x, origin_y);
    const int32_t mtf_luma_radius =
        std::max(0, int32_t(configuration[FOTUFILM_CONFIG_MTF_LUMA_RADIUS]));
    const int32_t grain_mode = int32_t(configuration[FOTUFILM_CONFIG_GRAIN_MODE]);
    const int32_t monochrome = (feature_mask & FOTUFILM_FRAME_MONOCHROME) != 0;

#define FOTUFILM_CPU_DEVELOP_ARGUMENTS \
    &in_r, &in_g, &in_b, &config_buf, &exposure_buf, width, height, \
    resolved.mtf_sigma_0, resolved.mtf_sigma_1, resolved.mtf_sigma_2, \
    resolved.mtf_luma_sigma, resolved.mtf_radius_0, resolved.mtf_radius_1, \
    resolved.mtf_radius_2, mtf_luma_radius, resolved.halation_stride_0, \
    resolved.halation_stride_1, resolved.halation_stride_2, \
    resolved.halation_strided_radius_0, resolved.halation_strided_radius_1, \
    resolved.halation_strided_radius_2, resolved.coupler_sigma, resolved.coupler_radius, \
    resolved.adjacency_sigma, resolved.adjacency_radius, \
    resolved.adjacency_secondary_sigma, resolved.adjacency_secondary_radius, \
    resolved.fringe_sigma, resolved.fringe_radius, resolved.grain_sigma, \
    resolved.grain_radius, resolved.grain_lambda, resolved.print_mtf_radius, seed, \
    resolved.reversal, monochrome, origin_x, origin_y, grain_mode, resolved.mottle_radius, \
    resolved.mottle_lambda, resolved.diffusion_stride_0, resolved.diffusion_stride_1, \
    resolved.diffusion_stride_2, resolved.diffusion_strided_radius_0, \
    resolved.diffusion_strided_radius_1, resolved.diffusion_strided_radius_2, \
    feature_mask, &film_tiles_buf, film_on ? 1 : 0, &density_buf

    const int32_t status = (feature_mask & FOTUFILM_FRAME_HALATION_ANNULAR) != 0
                               ? develop_flexible_annular(FOTUFILM_CPU_DEVELOP_ARGUMENTS)
                               : develop_flexible(FOTUFILM_CPU_DEVELOP_ARGUMENTS);
#undef FOTUFILM_CPU_DEVELOP_ARGUMENTS
    return status;
}

int32_t cpu_print_planes(const float *density, float *output, int32_t width, int32_t height,
                         const float *configuration, const float *film_lut,
                         const float *paper_lut, int32_t feature_mask) {
    halide_buffer_t density_buf, config_buf, film_buf, paper_buf, out_buf;
    halide_dimension_t dd[3], cd[1], fd[1], pd[1], od[3];
    init_planar(&density_buf, dd, const_cast<float *>(density), width, height, 3);
    init_planar(&out_buf, od, output, width, height, 3);
    init_flat(&config_buf, cd, configuration, FOTUFILM_FRAME_CONFIGURATION_COUNT);
    init_flat(&film_buf, fd, film_lut, kLutValueCount);
    init_flat(&paper_buf, pd, paper_lut, kLutValueCount);
    const bool reversal = (feature_mask & FOTUFILM_FRAME_REVERSAL) != 0;
    const bool monochrome = (feature_mask & FOTUFILM_FRAME_MONOCHROME) != 0;
    switch ((reversal ? 1 : 0) | (monochrome ? 2 : 0)) {
        case 0: return print_0(&density_buf, &config_buf, &film_buf, &paper_buf, &out_buf);
        case 1: return print_1(&density_buf, &config_buf, &film_buf, &paper_buf, &out_buf);
        case 2: return print_2(&density_buf, &config_buf, &film_buf, &paper_buf, &out_buf);
        default: return print_3(&density_buf, &config_buf, &film_buf, &paper_buf, &out_buf);
    }
}

/// Bounds of one tile: the interior lies inside the input planes, and origin + interior inside
/// the frame-sized output planes. Compared in 64 bits so hostile 32-bit values cannot wrap.
bool valid_cpu_tile_bounds(int32_t width, int32_t height, int32_t output_width,
                           int32_t output_height, int32_t origin_x, int32_t origin_y,
                           int32_t interior_left, int32_t interior_top,
                           int32_t interior_width, int32_t interior_height) {
    if (width <= 0 || height <= 0 || output_width <= 0 || output_height <= 0
        || interior_left < 0 || interior_top < 0 || interior_width <= 0
        || interior_height <= 0)
        return false;
    const int64_t left = interior_left;
    const int64_t top = interior_top;
    const int64_t columns = interior_width;
    const int64_t rows = interior_height;
    const int64_t destination_x = int64_t(origin_x) + left;
    const int64_t destination_y = int64_t(origin_y) + top;
    return left + columns <= width && top + rows <= height
        && destination_x >= 0 && destination_y >= 0
        && destination_x + columns <= output_width
        && destination_y + rows <= output_height;
}

/// Develops one tile (or one whole frame) and prints it, then copies the interior to the
/// frame-sized output planes at origin + interior. width/height are the input's own size, apron
/// included, and origin_x/origin_y place it in the frame so a spatial stage reads the neighbours
/// it would read in the whole frame.
int32_t cpu_process_tile(const float *input_r, const float *input_g, const float *input_b,
                         float *output_r, float *output_g, float *output_b, int32_t width,
                         int32_t height, int32_t output_width, int32_t output_height,
                         int32_t origin_x, int32_t origin_y, int32_t interior_left,
                         int32_t interior_top, int32_t interior_width, int32_t interior_height,
                         const float *configuration, const float *exposure_lut,
                         const float *film_lut, const float *paper_lut, int32_t feature_mask,
                         uint32_t seed) {
    if (!input_r || !input_g || !input_b || !output_r || !output_g || !output_b
        || !configuration
        || !valid_cpu_tile_bounds(width, height, output_width, output_height, origin_x,
                                  origin_y, interior_left, interior_top, interior_width,
                                  interior_height))
        return -1;
    const int64_t count = int64_t(width) * height;
    std::vector<float> out(size_t(count) * 3);
    if (feature_mask & FOTUFILM_FRAME_NO_FILM) {
        // Normal: the creative controls and the delivery basis, with nothing in the gate.
        halide_buffer_t in_r, in_g, in_b, config_buf, out_buf;
        halide_dimension_t dr[2], dg[2], db[2], cd[1], od[3];
        init_planar(&in_r, dr, const_cast<float *>(input_r), width, height, 0);
        init_planar(&in_g, dg, const_cast<float *>(input_g), width, height, 0);
        init_planar(&in_b, db, const_cast<float *>(input_b), width, height, 0);
        init_flat(&config_buf, cd, configuration, FOTUFILM_FRAME_CONFIGURATION_COUNT);
        init_planar(&out_buf, od, out.data(), width, height, 3);
        const int32_t status =
            plain_float(&in_r, &in_g, &in_b, &config_buf, origin_x, origin_y, &out_buf);
        if (status) return status;
    } else {
        if (!exposure_lut || !film_lut || !paper_lut) return -1;
        std::vector<float> density(size_t(count) * 3);
        int32_t status = 0;
        if (feature_mask & FOTUFILM_FRAME_DENSITY_IN) {
            // A scan arrives as its measured densities; the print stage is all that is left.
            std::copy_n(input_r, count, density.data());
            std::copy_n(input_g, count, density.data() + count);
            std::copy_n(input_b, count, density.data() + count * 2);
        } else {
            status = cpu_develop_planes(input_r, input_g, input_b, density.data(), width, height,
                                        origin_x, origin_y, configuration, exposure_lut,
                                        feature_mask, seed);
            if (status) return status;
        }
        if (feature_mask & FOTUFILM_FRAME_LIGHT_OUT) {
            out = density;
        } else {
            status = cpu_print_planes(density.data(), out.data(), width, height, configuration,
                                      film_lut, paper_lut, feature_mask);
            if (status) return status;
        }
    }
    // Only the interior reaches the frame: the apron exists to be read, not delivered.
    for (int32_t row = 0; row < interior_height; ++row) {
        const int64_t from = (int64_t(interior_top) + row) * width + interior_left;
        const int64_t to =
            (int64_t(origin_y) + interior_top + row) * output_width + origin_x + interior_left;
        std::copy_n(out.data() + from, interior_width, output_r + to);
        std::copy_n(out.data() + count + from, interior_width, output_g + to);
        std::copy_n(out.data() + count * 2 + from, interior_width, output_b + to);
    }
    return 0;
}

/// A separable Gaussian on one plane, clamped at the edges.
void gaussian_plane(const float *input, float *output, int32_t width, int32_t height, float sigma,
                    int32_t radius) {
    std::vector<float> weights(size_t(2 * radius + 1));
    float total = 0;
    for (int32_t i = -radius; i <= radius; ++i) {
        const float weight = std::exp(-float(i) * float(i) / (2 * sigma * sigma));
        weights[size_t(i + radius)] = weight;
        total += weight;
    }
    for (auto &weight : weights) weight /= total;
    std::vector<float> rows(size_t(width) * size_t(height));
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            float sum = 0;
            for (int32_t i = -radius; i <= radius; ++i)
                sum += input[int64_t(y) * width + std::min(std::max(x + i, 0), width - 1)]
                       * weights[size_t(i + radius)];
            rows[int64_t(y) * width + x] = sum;
        }
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            float sum = 0;
            for (int32_t i = -radius; i <= radius; ++i)
                sum += rows[int64_t(std::min(std::max(y + i, 0), height - 1)) * width + x]
                       * weights[size_t(i + radius)];
            output[int64_t(y) * width + x] = sum;
        }
}

/// Three box passes: the Gaussian's bounded approximation, as the CPU hosts run it.
void box_plane(const float *input, float *output, int32_t width, int32_t height, int32_t radius) {
    const int32_t window = 2 * radius + 1;
    std::vector<float> first(size_t(width) * size_t(height));
    std::vector<float> second(size_t(width) * size_t(height));
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            float sum = 0;
            for (int32_t i = -radius; i <= radius; ++i)
                sum += input[int64_t(y) * width + std::min(std::max(x + i, 0), width - 1)];
            first[int64_t(y) * width + x] = sum / float(window);
        }
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            float sum = 0;
            for (int32_t i = -radius; i <= radius; ++i)
                sum += first[int64_t(std::min(std::max(y + i, 0), height - 1)) * width + x];
            second[int64_t(y) * width + x] = sum / float(window);
        }
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            float sum = 0;
            for (int32_t i = -radius; i <= radius; ++i)
                sum += second[int64_t(y) * width + std::min(std::max(x + i, 0), width - 1)];
            output[int64_t(y) * width + x] = sum / float(window);
        }
}

}  // namespace
#endif  // FOTUFILM_HALIDE_WINDOWS_CPU

#if defined(_WIN32)
#define FOTUFILM_HALIDE_EXPORT __declspec(dllexport)
#else
#define FOTUFILM_HALIDE_EXPORT
#endif

/// Which device the engine develops on: 0 none, 1 CUDA, 2 Vulkan (`Device`). The editor reads it
/// to say when the machine has no Vulkan device, which this engine needs to develop at all.
extern "C" FOTUFILM_HALIDE_EXPORT int32_t fotufilm_halide_gpu_device(void) {
    return chosen_device();
}

/// Releases the device while its loader is still loaded. Windows runs library destructors during
/// DLL detach, after the Vulkan loader the driver registered may be gone, and NVIDIA's driver then
/// calls a null pointer. The device is shared by every engine in the process and lives until this
/// call or process exit (the exit handler registered with `chosen_device`); destroying an engine
/// does not release it. The Windows runner calls this once the window and its engine are gone
/// (`flutter_window.cpp`), so nothing is left for that destructor to touch. Safe to call more than
/// once; after it, device develops fail.
extern "C" FOTUFILM_HALIDE_EXPORT void fotufilm_halide_shutdown(void) {
    if (chosen_device() != kNone) release_device();
}

extern "C" int32_t fotufilm_halide_cuda_available(void) { return chosen_device() != kNone; }

extern "C" int32_t fotufilm_halide_cuda_prepare(
    int32_t, const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension, uint64_t spectral_cache_id) {
    const Device device = chosen_device();
    if (device == kNone) return -1;
    State &cache = state();
    std::lock_guard<std::mutex> lock(cache.mutex);
    return cache.ensure(device, exposure_lut, film_output_lut, paper_output_lut, lut_dimension,
                        spectral_cache_id);
}

extern "C" int32_t fotufilm_halide_cuda_process_srgb8(
    const uint8_t *input, uint8_t *output, int32_t width, int32_t height,
    const float *configuration, const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension, uint64_t spectral_cache_id,
    int32_t feature_mask, uint32_t seed) {
    return develop(input, output, width, height, 0, 0, configuration, exposure_lut,
                   film_output_lut, paper_output_lut, lut_dimension, spectral_cache_id,
                   feature_mask & ~FOTUFILM_FRAME_FLOAT_IO, seed,
                   Window{0, width, 0, height, 4});
}

extern "C" int32_t fotufilm_halide_cuda_process_linear_float(
    const float *input, float *output, int32_t width, int32_t height,
    int32_t origin_x, int32_t origin_y, const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    uint64_t spectral_cache_id, int32_t feature_mask, uint32_t seed) {
    return develop(input, output, width, height, origin_x, origin_y, configuration,
                   exposure_lut, film_output_lut, paper_output_lut, lut_dimension,
                   spectral_cache_id, feature_mask | FOTUFILM_FRAME_FLOAT_IO, seed,
                   Window{0, width, 0, height, 4});
}

extern "C" int32_t fotufilm_halide_cuda_process_linear_float_tile(
    const float *input, float *output, int32_t width, int32_t height,
    int32_t out_x, int32_t out_columns, int32_t out_y, int32_t out_rows,
    int32_t origin_x, int32_t origin_y, const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    uint64_t spectral_cache_id, int32_t feature_mask, uint32_t seed) {
    return develop(input, output, width, height, origin_x, origin_y, configuration,
                   exposure_lut, film_output_lut, paper_output_lut, lut_dimension,
                   spectral_cache_id, feature_mask | FOTUFILM_FRAME_FLOAT_IO, seed,
                   Window{out_x, out_columns, out_y, out_rows, 4});
}

extern "C" int32_t fotufilm_halide_cuda_process_light_grid(
    const float *input, float *grid_out, int32_t width, int32_t height,
    int32_t out_x, int32_t out_columns, int32_t out_y, int32_t out_rows,
    int32_t origin_x, int32_t origin_y, const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    uint64_t spectral_cache_id, int32_t feature_mask, uint32_t seed) {
    // Unit stride only, a cell a pixel, as Layered Transport's heads leave it: a coarser grid's
    // cells would not fall on the window's pixels.
    if (!configuration
        || fotufilm_halation_stride(
               std::max(0, int32_t(configuration[FOTUFILM_CONFIG_HALATION_RADIUS]))) != 1)
        return -1;
    return develop(input, grid_out, width, height, origin_x, origin_y, configuration,
                   exposure_lut, film_output_lut, paper_output_lut, lut_dimension,
                   spectral_cache_id,
                   (feature_mask | FOTUFILM_FRAME_FLOAT_IO | FOTUFILM_FRAME_LIGHT_OUT)
                       & ~FOTUFILM_FRAME_FIELDS_IN,
                   seed, Window{out_x, out_columns, out_y, out_rows, 3});
}

// Device pointers stay a JIT feature: the desktop hands frames over in host memory.
extern "C" int32_t fotufilm_halide_cuda_process_device_srgb8(
    uint64_t, uint64_t, int32_t, int32_t, const float *, const float *, const float *,
    const float *, int32_t, uint64_t, int32_t, uint32_t) { return -1; }
extern "C" int32_t fotufilm_halide_cuda_process_device_linear_float(
    uint64_t, uint64_t, int32_t, int32_t, int32_t, int32_t, const float *, const float *,
    const float *, const float *, int32_t, uint64_t, int32_t, uint32_t) { return -1; }

extern "C" int32_t fotufilm_halide_metal_available(void) { return 0; }

// Scan inversion on the CPU; the caller falls back to it when the device path (1) refuses.
extern "C" int32_t fotufilm_negative_scan(const float *in, float *out, int32_t w, int32_t h,
                                          const float *p, int32_t backend) {
    if (!in || !out || !p || w < 1 || h < 1 || w > 40000 || h > 40000
        || int64_t(w) * h > 150000000 || backend != 0) return -1;
    for (int c = 0; c < 3; ++c)
        if (!std::isfinite(p[c]) || !std::isfinite(p[c + 3]) || p[c] < 0 || p[c + 3] < p[c])
            return -1;
    if (!std::isfinite(p[6]) || p[6] < 0.1f || p[6] > 2.0f || !std::isfinite(p[7])) return -1;
    Buffer<float> input(const_cast<float *>(in), w, h, 3), output(out, w, h, 3);
    Buffer<float> params(const_cast<float *>(p), 8);
    return fotufilm_aot_negative_cpu(input, params, output);
}

// A scanned negative's light-frame division and plain reading (ScanPreparePipeline), in place.
extern "C" int32_t fotufilm_scan_prepare(const float *in, float *out, int32_t w, int32_t h,
                                         const float *light, int32_t lw, int32_t lh,
                                         const float *p) {
    if (!in || !out || !p || w < 1 || h < 1 || w > 40000 || h > 40000
        || int64_t(w) * h > 150000000) return -1;
    for (int i = 0; i < FOTUFILM_SCAN_PREPARE_PARAMETERS; ++i) if (!std::isfinite(p[i])) return -1;
    const bool lit = p[0] > 0.5f;
    if (lit && (!light || lw < 1 || lh < 1 || lw > 4096 || lh > 4096)) return -1;
    static const float none[3] = {1, 1, 1};
    auto input = Buffer<float>::make_interleaved(const_cast<float *>(in), w, h, 4);
    auto output = Buffer<float>::make_interleaved(out, w, h, 4);
    auto cells = Buffer<float>::make_interleaved(const_cast<float *>(lit ? light : none),
                                                 lit ? lw : 1, lit ? lh : 1, 3);
    Buffer<float> params(const_cast<float *>(p), FOTUFILM_SCAN_PREPARE_PARAMETERS);
    return fotufilm_aot_scan_prepare_cpu(input, cells, params, output);
}

// A trichromatic scan's layer and merge (Pipeline/Trichromatic.h); the measuring is shared C++.
extern "C" int32_t fotufilm_trichromatic_layer(const float *rgba, int32_t w, int32_t h,
                                               const float colour[3], float *layer) {
    float weights[3];
    if (!rgba || !layer || !fotufilm::trichromatic::valid_size(w, h)
        || !fotufilm::trichromatic::layer_weights(colour, weights)) return -1;
    auto input = Buffer<float>::make_interleaved(const_cast<float *>(rgba), w, h, 4);
    Buffer<float> output(layer, w, h), params(weights, 3);
    return fotufilm_aot_trichromatic_layer_cpu(input, params, output);
}

extern "C" int32_t fotufilm_trichromatic_merge(const float *red, const float *green,
                                               const float *blue, int32_t w, int32_t h,
                                               const float green_affine[6],
                                               const float blue_affine[6], uint8_t *file,
                                               int64_t size) {
    float p[15];
    if (!fotufilm::trichromatic::merge_header(red, green, blue, w, h, green_affine, blue_affine,
                                               file, size, p)) return -1;
    Buffer<float> r(const_cast<float *>(red), w, h), g(const_cast<float *>(green), w, h),
        b(const_cast<float *>(blue), w, h), params(p, 15);
    auto output = Buffer<uint16_t>::make_interleaved(
        reinterpret_cast<uint16_t *>(file + fotufilm::trichromatic::pixel_offset(h)), w, h, 3);
    return fotufilm_aot_trichromatic_merge_cpu(r, g, b, params, output);
}

// Layered Transport's spreading on the CPU; the desktop has no Metal (1).
extern "C" int32_t fotufilm_transport_available(int32_t backend) { return backend == 0; }

extern "C" int32_t fotufilm_transport_component(
    const float *exposure, float *accumulated, int32_t width, int32_t height, int32_t channels,
    const float *stencils, int32_t backend) {
    if (int32_t status = fotufilm_transport_validate(exposure, accumulated, width, height, channels,
                                                     stencils, backend)) return status;
    if (backend != 0) return -3;
    int32_t r[FOTUFILM_TRANSPORT_LEVELS];
    for (int l = 0; l < FOTUFILM_TRANSPORT_LEVELS; ++l) r[l] = int32_t(stencils[l]);
    Buffer<float> input(const_cast<float *>(exposure), width, height, channels);
    Buffer<float> sum(accumulated, width, height, channels);
    Buffer<float> table(const_cast<float *>(stencils), FOTUFILM_TRANSPORT_TABLE_FLOATS);
    Buffer<float> output(width, height, channels);
    int status = fotufilm_aot_transport_cpu(input, sum, table, r[0], r[1], r[2], r[3], r[4], r[5],
                                            r[6], r[7], r[8], r[9], r[10], r[11], r[12], output);
    if (!status) std::copy_n(output.data(), int64_t(width) * height * channels, accumulated);
    return status;
}

extern "C" fotufilm_transport_frame *fotufilm_transport_frame_begin(
    const float *scene, const float *configuration, float *sum, int32_t width, int32_t height,
    int32_t channels, int32_t backend) {
    if (backend != 0) return nullptr;
    return fotufilm::transport_frame::begin(fotufilm_aot_transport_domain_cpu,
                                            fotufilm_aot_transport_scene_cpu, nullptr, scene,
                                            configuration, sum, width, height, channels);
}

extern "C" int32_t fotufilm_transport_frame_add(fotufilm_transport_frame *frame,
                                                const float *configuration,
                                                const float *exposure_lut, const float *stencils) {
    return fotufilm::transport_frame::add(frame, configuration, exposure_lut, stencils);
}

extern "C" int32_t fotufilm_transport_frame_finish(fotufilm_transport_frame *frame, int32_t deliver) {
    return fotufilm::transport_frame::finish(frame, deliver);
}

// Metal has no meaning on this platform; the declarations in FotufilmTransport.h still need
// definitions, as they do beside the CUDA implementation.
extern "C" int32_t fotufilm_transport_metal_buffers_available(void) { return 0; }
extern "C" fotufilm_transport_frame *fotufilm_transport_frame_begin_metal(
    uint64_t, const float *, uint64_t, int32_t, int32_t, int32_t) { return nullptr; }

#if defined(FOTUFILM_HALIDE_WINDOWS_CPU)
/// This target was compiled against the CPU kernels (tools/generate-halide-cpu-windows.ps1): the
/// engine has a developer even where no Vulkan device answers.
extern "C" int32_t fotufilm_halide_available(void) { return 1; }
#else
/// No CPU kernels were linked: the engine develops on a device or not at all.
extern "C" int32_t fotufilm_halide_available(void) { return 0; }
#endif
// The Film tile builder needs the Halide compiler; the engine builds tiles in Swift instead.
extern "C" int32_t fotufilm_film_tile_build(int32_t, int32_t, int32_t, const float *, int32_t,
    const float *, const float *, int32_t, uint32_t, int32_t, float *) {
    return -3;
}
extern "C" int32_t fotufilm_halide_set_film_tiles(int32_t id, const float *tiles,
                                                  int64_t count) {
    State &cache = state();
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.released) return -1;
#if defined(FOTUFILM_HALIDE_WINDOWS_CPU)
    // A CPU-only host reads the tiles from host memory; there is no device copy to make.
    if (chosen_device() == kNone) return cpu_film_tiles().set(id, tiles, count) ? 0 : -1;
#endif
    return film_tile_store().set(id, tiles, count) ? 0 : -1;
}
extern "C" int32_t fotufilm_halide_set_extra_donor_lut(int32_t, const float *lut,
                                                       int64_t count) {
    if (!lut || count == 0) return 0;
    return count == int64_t(kLutValueCount) ? -2 : -1;
}

#if defined(FOTUFILM_HALIDE_WINDOWS_CPU)
// The entry points the portable developer reaches (Sources/FotufilmCore/HalideBackend.swift),
// answered by the CPU kernels. The argument order is FotufilmHalide.h's, which the engine
// already speaks through the device road.
extern "C" int32_t fotufilm_halide_develop(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height,
    const float *configuration,
    const float *exposure_lut, int32_t lut_dimension,
    int32_t feature_mask, uint32_t seed) {
    if (!input_r || !input_g || !input_b || !output_r || !output_g || !output_b
        || !configuration || !exposure_lut || width <= 0 || height <= 0
        || lut_dimension != kLutDimension)
        return -1;
    if (feature_mask & FOTUFILM_FRAME_NO_FILM) return -2;
    const int64_t count = int64_t(width) * height;
    std::vector<float> density(size_t(count) * 3);
    int32_t status = 0;
    if (feature_mask & FOTUFILM_FRAME_DENSITY_IN) {
        std::copy_n(input_r, count, density.data());
        std::copy_n(input_g, count, density.data() + count);
        std::copy_n(input_b, count, density.data() + count * 2);
    } else {
        status = cpu_develop_planes(input_r, input_g, input_b, density.data(), width, height,
                                    0, 0, configuration, exposure_lut, feature_mask, seed);
        if (status) return status;
    }
    std::copy_n(density.data(), count, output_r);
    std::copy_n(density.data() + count, count, output_g);
    std::copy_n(density.data() + count * 2, count, output_b);
    return 0;
}
extern "C" int32_t fotufilm_halide_print(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height,
    const float *configuration,
    const float *film_output_lut, const float *paper_output_lut,
    int32_t lut_dimension, int32_t feature_mask) {
    if (!input_r || !input_g || !input_b || !output_r || !output_g || !output_b
        || !configuration || !film_output_lut || !paper_output_lut || width <= 0 || height <= 0
        || lut_dimension != kLutDimension)
        return -1;
    const int64_t count = int64_t(width) * height;
    std::vector<float> density(size_t(count) * 3);
    std::copy_n(input_r, count, density.data());
    std::copy_n(input_g, count, density.data() + count);
    std::copy_n(input_b, count, density.data() + count * 2);
    std::vector<float> out(size_t(count) * 3);
    const int32_t status = cpu_print_planes(density.data(), out.data(), width, height,
                                            configuration, film_output_lut, paper_output_lut,
                                            feature_mask);
    if (status) return status;
    std::copy_n(out.data(), count, output_r);
    std::copy_n(out.data() + count, count, output_g);
    std::copy_n(out.data() + count * 2, count, output_b);
    return 0;
}
extern "C" int32_t fotufilm_halide_process(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height,
    const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    int32_t feature_mask, uint32_t seed) {
    if (lut_dimension != kLutDimension) return -1;
    return cpu_process_tile(input_r, input_g, input_b, output_r, output_g, output_b,
                            width, height, width, height, 0, 0, 0, 0, width, height,
                            configuration, exposure_lut, film_output_lut, paper_output_lut,
                            feature_mask, seed);
}
extern "C" int32_t fotufilm_halide_process_strip(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height,
    int32_t output_width, int32_t output_height,
    int32_t origin_x, int32_t origin_y,
    int32_t interior_top, int32_t interior_height,
    const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    int32_t feature_mask, uint32_t seed) {
    if (lut_dimension != kLutDimension) return -1;
    return cpu_process_tile(input_r, input_g, input_b, output_r, output_g, output_b,
                            width, height, output_width, output_height, origin_x, origin_y,
                            0, interior_top, width, interior_height,
                            configuration, exposure_lut, film_output_lut, paper_output_lut,
                            feature_mask, seed);
}
extern "C" int32_t fotufilm_halide_process_tile(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height, int32_t output_width, int32_t output_height,
    int32_t origin_x, int32_t origin_y, int32_t interior_left, int32_t interior_top,
    int32_t interior_width, int32_t interior_height,
    const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    int32_t feature_mask, uint32_t seed) {
    if (lut_dimension != kLutDimension) return -1;
    return cpu_process_tile(input_r, input_g, input_b, output_r, output_g, output_b,
                            width, height, output_width, output_height, origin_x, origin_y,
                            interior_left, interior_top, interior_width, interior_height,
                            configuration, exposure_lut, film_output_lut, paper_output_lut,
                            feature_mask, seed);
}
// Photographic record exposure needs a kernel compiled with it; the CPU set has none.
extern "C" int32_t fotufilm_halide_process_tile_with_exposure(
    const float *input_r, const float *input_g, const float *input_b,
    float *output_r, float *output_g, float *output_b,
    int32_t width, int32_t height, int32_t output_width, int32_t output_height,
    int32_t origin_x, int32_t origin_y, int32_t interior_left, int32_t interior_top,
    int32_t interior_width, int32_t interior_height,
    const float *configuration,
    const float *exposure_lut, const float *film_output_lut,
    const float *paper_output_lut, int32_t lut_dimension,
    int32_t feature_mask, uint32_t seed, const float *additional_record_exposure) {
    if (additional_record_exposure != nullptr) return -1;
    return fotufilm_halide_process_tile(
        input_r, input_g, input_b, output_r, output_g, output_b, width, height, output_width,
        output_height, origin_x, origin_y, interior_left, interior_top, interior_width,
        interior_height, configuration, exposure_lut, film_output_lut, paper_output_lut,
        lut_dimension, feature_mask, seed);
}
extern "C" int32_t fotufilm_halide_gaussian(
    const float *input, float *output, int32_t width, int32_t height,
    float sigma, int32_t radius) {
    if (!input || !output || width < 1 || height < 1 || radius < 0 || !(sigma > 0)) return -1;
    if (radius == 0) {
        std::copy_n(input, int64_t(width) * height, output);
        return 0;
    }
    gaussian_plane(input, output, width, height, sigma, radius);
    return 0;
}
extern "C" int32_t fotufilm_halide_approximate_gaussian(
    const float *input, float *output, int32_t width, int32_t height, int32_t radius) {
    if (!input || !output || width < 1 || height < 1 || radius < 0) return -1;
    if (radius == 0) {
        std::copy_n(input, int64_t(width) * height, output);
        return 0;
    }
    box_plane(input, output, width, height, radius);
    return 0;
}
#else
// No CPU kernels: the device entry points are all this build has.
extern "C" int32_t fotufilm_halide_develop(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, const float *, const float *, int32_t, int32_t,
    uint32_t) { return -1; }
extern "C" int32_t fotufilm_halide_print(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, const float *, const float *, const float *, int32_t,
    int32_t) { return -1; }
extern "C" int32_t fotufilm_halide_process(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, const float *, const float *, const float *,
    const float *, int32_t, int32_t, uint32_t) { return -1; }
extern "C" int32_t fotufilm_halide_process_strip(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
    const float *, const float *, const float *, const float *, int32_t,
    int32_t, uint32_t) { return -1; }
extern "C" int32_t fotufilm_halide_process_tile(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
    int32_t, int32_t, const float *, const float *, const float *, const float *,
    int32_t, int32_t, uint32_t) { return -1; }
extern "C" int32_t fotufilm_halide_process_tile_with_exposure(
    const float *, const float *, const float *, float *, float *, float *,
    int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
    int32_t, int32_t, const float *, const float *, const float *, const float *,
    int32_t, int32_t, uint32_t, const float *) { return -1; }
extern "C" int32_t fotufilm_halide_gaussian(
    const float *, float *, int32_t, int32_t, float, int32_t) { return -1; }
extern "C" int32_t fotufilm_halide_approximate_gaussian(
    const float *, float *, int32_t, int32_t, int32_t) { return -1; }
#endif  // FOTUFILM_HALIDE_WINDOWS_CPU
#endif
