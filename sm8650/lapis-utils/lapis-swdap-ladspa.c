/*
 * lapis-swdap-ladspa.c — Native Linux AArch64 LADSPA host for the Lenovo Yoga
 * Tab Plus (TB520FU) stock Dolby DAP engine (libswdap.so + dax-default.xml).
 *
 * Loads /usr/lib/lapis-dolby/libswdap.so via a file-backed MAP_FIXED AArch64
 * ELF loader and parses /usr/lib/lapis-dolby/dax-default.xml at runtime.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* Inline LADSPA v1.1 ABI definitions so no extra -devel header is required. */
typedef float LADSPA_Data;
typedef int LADSPA_Properties;
typedef int LADSPA_PortDescriptor;
typedef int LADSPA_PortRangeHintDescriptor;
typedef void *LADSPA_Handle;

#define LADSPA_PROPERTY_HARD_RT_CAPABLE 0x4
#define LADSPA_PORT_INPUT   0x1
#define LADSPA_PORT_OUTPUT  0x2
#define LADSPA_PORT_CONTROL 0x4
#define LADSPA_PORT_AUDIO   0x8

#define LADSPA_HINT_BOUNDED_BELOW 0x1
#define LADSPA_HINT_BOUNDED_ABOVE 0x2
#define LADSPA_HINT_TOGGLED       0x4
#define LADSPA_HINT_INTEGER       0x20
#define LADSPA_HINT_DEFAULT_MINIMUM 0x40
#define LADSPA_HINT_DEFAULT_LOW     0x80
#define LADSPA_HINT_DEFAULT_MIDDLE  0xC0
#define LADSPA_HINT_DEFAULT_HIGH    0x100
#define LADSPA_HINT_DEFAULT_MAXIMUM 0x140
#define LADSPA_HINT_DEFAULT_0       0x200
#define LADSPA_HINT_DEFAULT_1       0x240

typedef struct {
    LADSPA_PortRangeHintDescriptor HintDescriptor;
    LADSPA_Data LowerBound;
    LADSPA_Data UpperBound;
} LADSPA_PortRangeHint;

typedef struct _LADSPA_Descriptor {
    unsigned long UniqueID;
    const char *Label;
    LADSPA_Properties Properties;
    const char *Name;
    const char *Maker;
    const char *Copyright;
    unsigned long PortCount;
    const LADSPA_PortDescriptor *PortDescriptors;
    const char *const *PortNames;
    const LADSPA_PortRangeHint *PortRangeHints;
    void *ImplementationData;
    LADSPA_Handle (*instantiate)(const struct _LADSPA_Descriptor *Descriptor, unsigned long SampleRate);
    void (*connect_port)(LADSPA_Handle Instance, unsigned long Port, LADSPA_Data *DataLocation);
    void (*activate)(LADSPA_Handle Instance);
    void (*run)(LADSPA_Handle Instance, unsigned long SampleCount);
    void (*run_adding)(LADSPA_Handle Instance, unsigned long SampleCount);
    void (*set_run_adding_gain)(LADSPA_Handle Instance, LADSPA_Data Gain);
    void (*deactivate)(LADSPA_Handle Instance);
    void (*cleanup)(LADSPA_Handle Instance);
} LADSPA_Descriptor;

#ifndef DT_ANDROID_RELA
#define DT_ANDROID_RELA   0x60000011
#define DT_ANDROID_RELASZ 0x60000012
#endif
#ifndef DT_RELR
#define DT_RELR   36
#define DT_RELRSZ 35
#endif
#ifndef R_AARCH64_RELATIVE
#define R_AARCH64_RELATIVE  1027
#define R_AARCH64_GLOB_DAT  1025
#define R_AARCH64_JUMP_SLOT 1026
#define R_AARCH64_ABS64     257
#endif

#define DEFAULT_SWDAP_LIB "/usr/lib/lapis-dolby/libswdap.so"
#define DEFAULT_SWDAP_XML "/usr/lib/lapis-dolby/dax-default.xml"

#define DAP_BLOCK_FRAMES 256
/* Impulse peak of the bundled DAP at 32, 44.1 and 48 kHz, plus staging. */
#define DAP_LATENCY_FRAMES (960 + DAP_BLOCK_FRAMES)
#define DAP_NBANDS       20

static const uint32_t DAP_BAND_FREQS[DAP_NBANDS] = {
    47, 141, 234, 328, 469, 656, 844, 1031, 1313, 1688,
    2250, 3000, 3750, 4688, 5813, 7125, 9000, 11250, 13875, 19688
};

/* ---------- Minimal Android libc/liblog/libcutils shims ---------- */

static int shim_android_log_print(int prio, const char *tag, const char *fmt, ...) {
    (void)prio; (void)tag; (void)fmt;
    return 0;
}
static int shim_android_log_is_loggable_len(int prio, const char *tag, size_t len, int def) {
    (void)prio; (void)tag; (void)len; (void)def;
    return 0;
}
static void shim_android_log_assert(const char *cond, const char *tag, const char *fmt, ...) {
    (void)cond; (void)tag; (void)fmt;
    abort();
}
static int shim_system_property_get(const char *name, char *value) {
    (void)name;
    if (value) value[0] = '\0';
    return 0;
}
static int shim_property_get(const char *key, char *value, const char *def) {
    (void)key;
    if (!def) def = "";
    size_t n = strlen(def);
    if (n >= 92) n = 91;
    memcpy(value, def, n);
    value[n] = '\0';
    return (int)n;
}
static int shim_property_get_bool(const char *key, int def) { (void)key; return def; }
static int32_t shim_property_get_int32(const char *key, int32_t def) { (void)key; return def; }
static size_t shim_strlcpy(char *dst, const char *src, size_t siz) {
    size_t slen = strlen(src);
    if (siz > 0) {
        size_t n = slen < siz - 1 ? slen : siz - 1;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return slen;
}
static size_t shim_strlcat(char *dst, const char *src, size_t siz) {
    size_t dlen = strnlen(dst, siz);
    size_t slen = strlen(src);
    if (dlen == siz) return siz + slen;
    size_t rem = siz - dlen - 1;
    size_t n = slen < rem ? slen : rem;
    memcpy(dst + dlen, src, n);
    dst[dlen + n] = '\0';
    return dlen + slen;
}
static void *shim_new(size_t n) { return malloc(n ? n : 1); }
static void shim_del(void *p) { free(p); }
static int shim_cxa_finalize(void *dso) { (void)dso; return 0; }
static void shim_stub_noop(void) {}
static uint64_t shim_dummy_global[16];

static void *resolve_external(const char *name) {
    static const struct { const char *n; void *p; } map[] = {
        {"malloc", (void *)malloc},
        {"free", (void *)free},
        {"memcpy", (void *)memcpy},
        {"memmove", (void *)memmove},
        {"memset", (void *)memset},
        {"memcmp", (void *)memcmp},
        {"strlen", (void *)strlen},
        {"strcmp", (void *)strcmp},
        {"strncmp", (void *)strncmp},
        {"strncpy", (void *)strncpy},
        {"strstr", (void *)strstr},
        {"strtok", (void *)strtok},
        {"strtoul", (void *)strtoul},
        {"strlcpy", (void *)shim_strlcpy},
        {"strlcat", (void *)shim_strlcat},
        {"atoi", (void *)atoi},
        {"fopen", (void *)fopen},
        {"fwrite", (void *)fwrite},
        {"fclose", (void *)fclose},
        {"cosf", (void *)cosf},
        {"sinf", (void *)sinf},
        {"sincosf", (void *)sincosf},
        {"powf", (void *)powf},
        {"logf", (void *)logf},
        {"log10f", (void *)log10f},
        {"frexpf", (void *)frexpf},
        {"getauxval", (void *)getauxval},
        {"abort", (void *)abort},
        {"_exit", (void *)_exit},
        {"__stack_chk_fail", (void *)abort},
        {"__cxa_finalize", (void *)shim_cxa_finalize},
        {"__cxa_pure_virtual", (void *)abort},
        {"pthread_mutex_init", (void *)pthread_mutex_init},
        {"pthread_mutex_destroy", (void *)pthread_mutex_destroy},
        {"pthread_mutex_lock", (void *)pthread_mutex_lock},
        {"pthread_mutex_trylock", (void *)pthread_mutex_trylock},
        {"pthread_mutex_unlock", (void *)pthread_mutex_unlock},
        {"pthread_mutexattr_init", (void *)pthread_mutexattr_init},
        {"pthread_mutexattr_destroy", (void *)pthread_mutexattr_destroy},
        {"pthread_mutexattr_settype", (void *)pthread_mutexattr_settype},
        {"__android_log_print", (void *)shim_android_log_print},
        {"__android_log_is_loggable_len", (void *)shim_android_log_is_loggable_len},
        {"__android_log_assert", (void *)shim_android_log_assert},
        {"__system_property_get", (void *)shim_system_property_get},
        {"property_get", (void *)shim_property_get},
        {"property_get_bool", (void *)shim_property_get_bool},
        {"property_get_int32", (void *)shim_property_get_int32},
        {"_Znwm", (void *)shim_new},
        {"_Znam", (void *)shim_new},
        {"_ZdlPv", (void *)shim_del},
        {"_ZdaPv", (void *)shim_del},
        {"_ZN7android9SingletonINS_19PregainSynchronizerEE5sLockE", (void *)&shim_dummy_global[0]},
        {"_ZN7android9SingletonINS_19PregainSynchronizerEE9sInstanceE", (void *)&shim_dummy_global[8]},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcmp(name, map[i].n) == 0) return map[i].p;
    }
    return (void *)shim_stub_noop;
}

/* ---------- dap_cpdp ABI structs & function table ---------- */

typedef struct {
    uint64_t sample_rate;
    uint32_t mi_enable;
    uint32_t pad0;
    uint64_t mode_flag;
    const char *license_str;
    uint64_t license_size;
    uint32_t f40;
    uint32_t f44;
    uint32_t vbass_enable;
    uint32_t max_ch;
    uint64_t f56;
} dap_cpdp_init_info;

typedef struct {
    unsigned int nchannel;
    uint32_t pad0;
    int64_t nstride;
    int data_type;
    uint32_t pad1;
    void **ppdata;
} dlb_buffer;

typedef struct {
    uint8_t raw[40];
} dap_cpdp_metadata_out;

typedef struct {
    const char *(*get_version)(void);
    size_t (*query_memory)(const dap_cpdp_init_info *);
    size_t (*query_scratch)(const dap_cpdp_init_info *);
    void *(*init)(const dap_cpdp_init_info *, void *);
    void (*shutdown)(void *);
    int (*output_mode_set)(void *, int, int, const void *);
    int (*prepare)(void *, unsigned, const dlb_buffer *, unsigned, const void *,
                   const void *, const void *, const void *, const void *, int, int);
    dap_cpdp_metadata_out (*process)(void *, const dlb_buffer *, void *);

    /* Optimizer & GEQ & IEQ */
    int (*audio_optimizer_enable_set)(void *, int);
    int (*audio_optimizer_bands_set)(void *, unsigned, const uint32_t *, const int32_t *const *);
    int (*graphic_equalizer_enable_set)(void *, int);
    int (*graphic_equalizer_bands_set)(void *, unsigned, const uint32_t *, const int32_t *);
    int (*ieq_enable_set)(void *, int);
    int (*ieq_amount_set)(void *, int);
    int (*ieq_bands_set)(void *, unsigned, const uint32_t *, const int32_t *);

    /* Regulator & Bass MBDRC */
    int (*regulator_enable_set)(void *, int);
    int (*regulator_tuning_set)(void *, unsigned, const uint32_t *, const int32_t *, const int32_t *, const int32_t *);
    int (*regulator_speaker_distortion_enable_set)(void *, int);
    int (*regulator_sibilance_suppress_enable_set)(void *, int);
    int (*regulator_sibilance_suppress_amounts_set)(void *, unsigned, const int32_t *const *);
    int (*regulator_overdrive_set)(void *, int);
    int (*regulator_timbre_preservation_set)(void *, int);
    int (*regulator_stress_amount_set)(void *, unsigned, const int32_t *);
    int (*regulator_distortion_slope_set)(void *, int);
    int (*bass_mbdrc_enable_set)(void *, int);
    int (*bass_mbdrc_tuning_set)(void *, const int32_t *const *);

    /* Bass enhancer & Virtual Bass */
    int (*bass_enhancer_enable_set)(void *, int);
    int (*bass_enhancer_boost_set)(void *, int);
    int (*bass_enhancer_cutoff_frequency_set)(void *, int);
    int (*bass_enhancer_width_set)(void *, int);
    int (*virtual_bass_mode_set)(void *, int);
    int (*virtual_bass_overall_gain_set)(void *, int);
    int (*virtual_bass_slope_gain_set)(void *, int);
    int (*virtual_bass_mix_freqs_set)(void *, int, int);
    int (*virtual_bass_src_freqs_set)(void *, int, int);
    int (*virtual_bass_subgains_set)(void *, unsigned, const int32_t *);
    int (*virtual_bass_harmgains_set)(void *, unsigned, const int32_t *);
    int (*virtual_bass_hybgains_set)(void *, unsigned, const int32_t *);
    int (*virtual_bass_rolloff_gain_set)(void *, int);
    int (*virtual_bass_blend_linear_gain_set)(void *, int);
    int (*virtual_bass_mix_frequency_set)(void *, int, int);
    int (*virtual_bass_compressor_tuning_set)(void *, const int32_t *);

    /* Dialogue, Surround, Virtualizer */
    int (*de_enable_set)(void *, int);
    int (*de_amount_set)(void *, int);
    int (*de_ducking_set)(void *, int);
    int (*surround_decoder_enable_set)(void *, int);
    int (*surround_boost_set)(void *, int);
    int (*speaker_virtualizer_mode_set)(void *, int);
    int (*headphone_virtualizer_mode_set)(void *, int);
    int (*advanced_speaker_virtualizer_start_bin_set)(void *, int);
    int (*advanced_speaker_virtualizer_rendering_config_set)(void *, const int32_t *);
    int (*advanced_headphone_virtualizer_rendering_config_set)(void *, const int32_t *);
    int (*advanced_headphone_virtualizer_lr_angle_set)(void *, int);
    int (*virtualizer_start_band_set)(void *, int);
    int (*virtualizer_front_speaker_angle_set)(void *, int);
    int (*virtualizer_height_speaker_angle_set)(void *, int);
    int (*virtualizer_surround_speaker_angle_set)(void *, int);
    int (*virtualizer_rear_surround_speaker_angle_set)(void *, int);
    int (*virtualizer_rear_height_speaker_angle_set)(void *, int);
    int (*headphone_virtualizer_steerer_source_distance_set)(void *, int);

    /* Volume leveler, Volmax, Peak, Gains */
    int (*volume_leveler_enable_set)(void *, int);
    int (*volume_leveler_amount_set)(void *, int);
    int (*volume_leveler_in_target_set)(void *, int);
    int (*volume_leveler_out_target_set)(void *, int);
    int (*volume_leveler_compressor_enable_set)(void *, int);
    int (*volume_modeler_enable_set)(void *, int);
    int (*volume_modeler_calibration_set)(void *, int);
    int (*volmax_boost_set)(void *, int);
    int (*peak_limiter_peak_set)(void *, int);
    int (*calibration_boost_set)(void *, int);
    int (*pregain_set)(void *, int);
    int (*postgain_set)(void *, int);

    /* Media Intelligence adaptive steering */
    int (*mi2dv_leveler_steering_enable_set)(void *, int);
    int (*mi2ieq_steering_enable_set)(void *, int);
    int (*mi2dialog_enhancer_steering_enable_set)(void *, int);
    int (*mi2surround_compressor_steering_enable_set)(void *, int);
    int (*mi2adaptive_virtualizer_steering_enable_set)(void *, int);
    int (*mi2virtualizer_binaural_steering_enable_set)(void *, int);
} DapApi;

typedef struct {
    uint8_t *base;
    size_t span;
    const Elf64_Sym *dynsym;
    const char *dynstr;
    size_t nsyms;
    DapApi api;
    int loaded;
} SwdapElf;

/* ---------- Parsed dax-default.xml structures ---------- */

typedef struct {
    int32_t ieq_preset;
    int32_t ieq_enable;
    int32_t ieq_amount;
    int32_t calibration_boost;
    int32_t mi_dialog_steering;
    int32_t dialog_enable;
    int32_t dialog_amount;
    int32_t dialog_ducking;
    int32_t mi_virt_binaural;
    int32_t peak_value;
    int32_t surround_decoder_enable;
    int32_t surround_boost;
    int32_t volmax_boost;
    int32_t volume_leveler_enable;
    int32_t volume_leveler_amount;
    int32_t volume_leveler_in_target;
    int32_t volume_leveler_out_target;
    int32_t geq_enable;
    int32_t virtualizer_enable;
    int32_t virtualizer_start_band;
    int32_t hp_virt_distance;
    int32_t bass_enhancer_enable;
    int32_t vbass_process_enable;
} DaxProfileEp;

typedef struct {
    int32_t mi_dv_leveler;
    int32_t mi_ieq;
    int32_t mi_surround_comp;
    int32_t mi_adaptive_virt;
    int32_t volume_modeler_enable;
    int32_t hp_virt_mode;
    int32_t hp_virt_lr_angle;
    int32_t hp_virt_cfg[8];
    DaxProfileEp ep[3]; /* 0=speaker, 1=headphone, 2=other */
} DaxProfile;

typedef struct {
    int32_t opt_enable;
    int32_t opt_l[DAP_NBANDS];
    int32_t opt_r[DAP_NBANDS];
    int32_t reg_enable;
    int32_t reg_spk_dist_enable;
    int32_t reg_sib_enable;
    int32_t reg_low[DAP_NBANDS];
    int32_t reg_high[DAP_NBANDS];
    int32_t reg_iso[DAP_NBANDS];
    int32_t reg_sib_l[6];
    int32_t reg_sib_r[6];
    int32_t reg_overdrive;
    int32_t reg_timbre;
    int32_t reg_stress[4];
    int32_t reg_dist_slope;
    int32_t bass_boost;
    int32_t bass_cutoff;
    int32_t bass_width;
    int32_t spk_virt_mode;
    int32_t spk_virt_start_bin;
    int32_t spk_virt_cfg[8];
    int32_t virt_front_angle;
    int32_t virt_height_angle;
    int32_t virt_surr_angle;
    int32_t virt_rear_surr_angle;
    int32_t virt_rear_height_angle;
    int32_t vb_mode;
    int32_t vb_overall_gain;
    int32_t vb_slope_gain;
    int32_t vb_mix_low, vb_mix_high;
    int32_t vb_src_low, vb_src_high;
    int32_t vb_subgains[3];
    int32_t vb_harmgains[4];
    int32_t vb_hybgains[6];
    int32_t vb_rolloff_gain;
    int32_t vb_blend_linear_gain;
    int32_t vb_mix_freq_low, vb_mix_freq_high;
    int32_t vb_comp[7];
    int32_t mbdrc_enable;
    int32_t mbdrc[80];
    int32_t vol_modeler_cal;
    int32_t vol_leveler_comp_enable;
} DaxTuning;

/* Profile index mapping: 0=Dynamic(0), 1=Movie(1), 2=Music(2), 3=Game(8), 4=Voice(3), 5=Spatial(4) */
#define NUM_PROFILES 6

typedef struct {
    int32_t ieq[4][DAP_NBANDS]; /* 1=detailed, 2=balanced, 3=warm */
    DaxProfile profiles[NUM_PROFILES];
    DaxTuning tunings[3]; /* 0=speaker_landscape, 1=headphone, 2=unknown */
    int loaded;
} DaxXml;

static pthread_mutex_t g_loader_lock = PTHREAD_MUTEX_INITIALIZER;
static SwdapElf g_elf;
static DaxXml g_xml;

/* ---------- SELinux-clean AArch64 ELF Loader (file-backed RX!) ---------- */

static int64_t read_sleb128(const uint8_t **p, const uint8_t *end) {
    int64_t val = 0;
    unsigned shift = 0;
    uint8_t b = 0;
    while (*p < end) {
        b = *(*p)++;
        val |= (int64_t)(b & 0x7f) << shift;
        shift += 7;
        if (!(b & 0x80)) break;
    }
    if (shift < 64 && (b & 0x40)) val |= -(1LL << shift);
    return val;
}

static int apply_rela_entry(SwdapElf *e, uint64_t r_offset, uint64_t r_info, int64_t r_addend) {
    uint32_t type = ELF64_R_TYPE(r_info);
    uint32_t sym_idx = ELF64_R_SYM(r_info);
    uint64_t *slot = (uint64_t *)(e->base + r_offset);
    if (type == R_AARCH64_RELATIVE) {
        *slot = (uint64_t)e->base + r_addend;
        return 0;
    }
    if (type == R_AARCH64_ABS64 || type == R_AARCH64_GLOB_DAT || type == R_AARCH64_JUMP_SLOT) {
        const Elf64_Sym *sym = &e->dynsym[sym_idx];
        uint64_t addr = 0;
        if (sym->st_shndx != SHN_UNDEF) {
            addr = (uint64_t)e->base + sym->st_value;
        } else {
            const char *name = e->dynstr + sym->st_name;
            addr = (uint64_t)resolve_external(name);
        }
        *slot = addr + r_addend;
        return 0;
    }
    return -1;
}

static void *find_sym(const SwdapElf *e, const char *name) {
    for (size_t i = 0; i < e->nsyms; i++) {
        if (e->dynsym[i].st_shndx != SHN_UNDEF &&
            strcmp(e->dynstr + e->dynsym[i].st_name, name) == 0) {
            return e->base + e->dynsym[i].st_value;
        }
    }
    return NULL;
}

static int load_swdap_elf(const char *path, SwdapElf *out) {
    memset(out, 0, sizeof(*out));
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        return -1;
    }
    uint8_t *file = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (file == MAP_FAILED) {
        close(fd);
        return -1;
    }

    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 ||
        eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_machine != EM_AARCH64) {
        munmap(file, (size_t)st.st_size);
        close(fd);
        return -1;
    }

    const Elf64_Phdr *ph = (const Elf64_Phdr *)(file + eh->e_phoff);
    size_t pagesz = (size_t)sysconf(_SC_PAGESIZE);

    uint64_t min_v = UINT64_MAX, max_v = 0;
    const Elf64_Phdr *dyn_ph = NULL;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD) {
            if (ph[i].p_vaddr < min_v) min_v = ph[i].p_vaddr;
            uint64_t end = ph[i].p_vaddr + ph[i].p_memsz;
            if (end > max_v) max_v = end;
        } else if (ph[i].p_type == PT_DYNAMIC) {
            dyn_ph = &ph[i];
        }
    }
    if (!dyn_ph || min_v >= max_v) {
        munmap(file, (size_t)st.st_size);
        close(fd);
        return -1;
    }
    min_v &= ~(pagesz - 1);
    max_v = (max_v + pagesz - 1) & ~(pagesz - 1);
    size_t span = (size_t)(max_v - min_v);

    /* Reserve address space with PROT_NONE, then map each PT_LOAD directly
     * from fd with its final permissions (file-backed RX avoids SELinux execmem). */
    uint8_t *region = mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (region == MAP_FAILED) {
        munmap(file, (size_t)st.st_size);
        close(fd);
        return -1;
    }
    out->base = region - min_v;
    out->span = span;

    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        uint64_t seg_start = ph[i].p_vaddr & ~(pagesz - 1);
        uint64_t file_off  = ph[i].p_offset & ~(pagesz - 1);
        uint64_t page_off  = ph[i].p_vaddr - seg_start;
        uint64_t file_end  = (ph[i].p_vaddr + ph[i].p_filesz + pagesz - 1) & ~(pagesz - 1);
        uint64_t mem_end   = (ph[i].p_vaddr + ph[i].p_memsz + pagesz - 1) & ~(pagesz - 1);
        int prot = 0;
        if (ph[i].p_flags & PF_R) prot |= PROT_READ;
        if (ph[i].p_flags & PF_W) prot |= PROT_WRITE;
        if (ph[i].p_flags & PF_X) prot |= PROT_EXEC;

        if (ph[i].p_filesz > 0) {
            void *m = mmap(out->base + seg_start, (size_t)(file_end - seg_start),
                           prot, MAP_PRIVATE | MAP_FIXED, fd, (off_t)file_off);
            if (m == MAP_FAILED) {
                munmap(region, span);
                munmap(file, (size_t)st.st_size);
                close(fd);
                return -1;
            }
        }
        /* Zero-fill partial BSS tail inside last file-backed page */
        if ((prot & PROT_WRITE) && ph[i].p_memsz > ph[i].p_filesz) {
            uint64_t bss_start = ph[i].p_vaddr + ph[i].p_filesz;
            uint64_t zero_end = file_end < (ph[i].p_vaddr + ph[i].p_memsz)
                                ? file_end : (ph[i].p_vaddr + ph[i].p_memsz);
            if (zero_end > bss_start) {
                memset(out->base + bss_start, 0, (size_t)(zero_end - bss_start));
            }
            if (mem_end > file_end) {
                void *m = mmap(out->base + file_end, (size_t)(mem_end - file_end),
                               prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
                if (m == MAP_FAILED) {
                    munmap(region, span);
                    munmap(file, (size_t)st.st_size);
                    close(fd);
                    return -1;
                }
            }
        }
        (void)page_off;
    }

    const Elf64_Shdr *sh = (const Elf64_Shdr *)(file + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type == SHT_DYNSYM) {
            out->nsyms = sh[i].sh_size / sizeof(Elf64_Sym);
        }
    }
    uint64_t dyn_vaddr = dyn_ph->p_vaddr;
    munmap(file, (size_t)st.st_size);
    close(fd);

    const Elf64_Dyn *dyn = (const Elf64_Dyn *)(out->base + dyn_vaddr);
    const uint8_t *android_rela = NULL; size_t android_relasz = 0;
    const uint64_t *relr = NULL; size_t relrsz = 0;
    const Elf64_Rela *jmprel = NULL; size_t pltrelsz = 0;
    const Elf64_Rela *rela = NULL; size_t relasz = 0;
    uint64_t *init_arr = NULL; size_t init_arrsz = 0;

    for (; dyn->d_tag != DT_NULL; dyn++) {
        switch (dyn->d_tag) {
            case DT_SYMTAB: out->dynsym = (const Elf64_Sym *)(out->base + dyn->d_un.d_ptr); break;
            case DT_STRTAB: out->dynstr = (const char *)(out->base + dyn->d_un.d_ptr); break;
            case DT_RELA: rela = (const Elf64_Rela *)(out->base + dyn->d_un.d_ptr); break;
            case DT_RELASZ: relasz = dyn->d_un.d_val; break;
            case DT_ANDROID_RELA: android_rela = out->base + dyn->d_un.d_ptr; break;
            case DT_ANDROID_RELASZ: android_relasz = dyn->d_un.d_val; break;
            case DT_RELR: relr = (const uint64_t *)(out->base + dyn->d_un.d_ptr); break;
            case DT_RELRSZ: relrsz = dyn->d_un.d_val; break;
            case DT_JMPREL: jmprel = (const Elf64_Rela *)(out->base + dyn->d_un.d_ptr); break;
            case DT_PLTRELSZ: pltrelsz = dyn->d_un.d_val; break;
            case DT_INIT_ARRAY: init_arr = (uint64_t *)(out->base + dyn->d_un.d_ptr); break;
            case DT_INIT_ARRAYSZ: init_arrsz = dyn->d_un.d_val; break;
        }
    }

    if (relr && relrsz) {
        size_t n = relrsz / sizeof(uint64_t);
        uint64_t *where = NULL;
        for (size_t i = 0; i < n; i++) {
            uint64_t entry = relr[i];
            if ((entry & 1) == 0) {
                where = (uint64_t *)(out->base + entry);
                *where++ += (uint64_t)out->base;
            } else {
                for (uint64_t bits = entry >> 1, idx = 0; bits != 0; bits >>= 1, idx++) {
                    if (bits & 1) where[idx] += (uint64_t)out->base;
                }
                where += 63;
            }
        }
    }

    if (android_rela && android_relasz > 4 && memcmp(android_rela, "APS2", 4) == 0) {
        const uint8_t *p = android_rela + 4;
        const uint8_t *end = android_rela + android_relasz;
        int64_t remaining = read_sleb128(&p, end);
        uint64_t r_offset = (uint64_t)read_sleb128(&p, end);
        int64_t r_addend = 0;
        while (remaining > 0 && p < end) {
            int64_t gsize = read_sleb128(&p, end);
            int64_t gflags = read_sleb128(&p, end);
            int64_t g_delta = (gflags & 2) ? read_sleb128(&p, end) : 0;
            uint64_t g_info = (gflags & 1) ? (uint64_t)read_sleb128(&p, end) : 0;
            if ((gflags & 8) && (gflags & 4)) r_addend += read_sleb128(&p, end);
            if (!(gflags & 8)) r_addend = 0;
            for (int64_t i = 0; i < gsize; i++) {
                r_offset += (gflags & 2) ? (uint64_t)g_delta : (uint64_t)read_sleb128(&p, end);
                uint64_t r_info = (gflags & 1) ? g_info : (uint64_t)read_sleb128(&p, end);
                if ((gflags & 8) && !(gflags & 4)) r_addend += read_sleb128(&p, end);
                if (apply_rela_entry(out, r_offset, r_info, r_addend) < 0) return -1;
            }
            remaining -= gsize;
        }
    }

    if (rela && relasz) {
        for (size_t i = 0; i < relasz / sizeof(Elf64_Rela); i++)
            if (apply_rela_entry(out, rela[i].r_offset, rela[i].r_info, rela[i].r_addend) < 0) return -1;
    }
    if (jmprel && pltrelsz) {
        for (size_t i = 0; i < pltrelsz / sizeof(Elf64_Rela); i++)
            if (apply_rela_entry(out, jmprel[i].r_offset, jmprel[i].r_info, jmprel[i].r_addend) < 0) return -1;
    }

    if (init_arr && init_arrsz) {
        for (size_t i = 0; i < init_arrsz / sizeof(uint64_t); i++) {
            if (init_arr[i]) ((void (*)(void))init_arr[i])();
        }
    }

#define LOAD_SYM(field, symname) do { \
    *(void **)(&out->api.field) = find_sym(out, symname); \
} while (0)

    LOAD_SYM(get_version, "dap_cpdp_get_version");
    LOAD_SYM(query_memory, "dap_cpdp_query_memory");
    LOAD_SYM(query_scratch, "dap_cpdp_query_scratch");
    LOAD_SYM(init, "dap_cpdp_init");
    LOAD_SYM(shutdown, "dap_cpdp_shutdown");
    LOAD_SYM(output_mode_set, "dap_cpdp_output_mode_set");
    LOAD_SYM(prepare, "dap_cpdp_prepare");
    LOAD_SYM(process, "dap_cpdp_process");

    LOAD_SYM(audio_optimizer_enable_set, "dap_cpdp_audio_optimizer_enable_set");
    LOAD_SYM(audio_optimizer_bands_set, "dap_cpdp_audio_optimizer_bands_set");
    LOAD_SYM(graphic_equalizer_enable_set, "dap_cpdp_graphic_equalizer_enable_set");
    LOAD_SYM(graphic_equalizer_bands_set, "dap_cpdp_graphic_equalizer_bands_set");
    LOAD_SYM(ieq_enable_set, "dap_cpdp_ieq_enable_set");
    LOAD_SYM(ieq_amount_set, "dap_cpdp_ieq_amount_set");
    LOAD_SYM(ieq_bands_set, "dap_cpdp_ieq_bands_set");

    LOAD_SYM(regulator_enable_set, "dap_cpdp_regulator_enable_set");
    LOAD_SYM(regulator_tuning_set, "dap_cpdp_regulator_tuning_set");
    LOAD_SYM(regulator_speaker_distortion_enable_set, "dap_cpdp_regulator_speaker_distortion_enable_set");
    LOAD_SYM(regulator_sibilance_suppress_enable_set, "dap_cpdp_regulator_sibilance_suppress_enable_set");
    LOAD_SYM(regulator_sibilance_suppress_amounts_set, "dap_cpdp_regulator_sibilance_suppress_amounts_set");
    LOAD_SYM(regulator_overdrive_set, "dap_cpdp_regulator_overdrive_set");
    LOAD_SYM(regulator_timbre_preservation_set, "dap_cpdp_regulator_timbre_preservation_set");
    LOAD_SYM(regulator_stress_amount_set, "dap_cpdp_regulator_stress_amount_set");
    LOAD_SYM(regulator_distortion_slope_set, "dap_cpdp_regulator_distortion_slope_set");
    LOAD_SYM(bass_mbdrc_enable_set, "dap_cpdp_bass_mbdrc_enable_set");
    LOAD_SYM(bass_mbdrc_tuning_set, "dap_cpdp_bass_mbdrc_tuning_set");

    LOAD_SYM(bass_enhancer_enable_set, "dap_cpdp_bass_enhancer_enable_set");
    LOAD_SYM(bass_enhancer_boost_set, "dap_cpdp_bass_enhancer_boost_set");
    LOAD_SYM(bass_enhancer_cutoff_frequency_set, "dap_cpdp_bass_enhancer_cutoff_frequency_set");
    LOAD_SYM(bass_enhancer_width_set, "dap_cpdp_bass_enhancer_width_set");
    LOAD_SYM(virtual_bass_mode_set, "dap_cpdp_virtual_bass_mode_set");
    LOAD_SYM(virtual_bass_overall_gain_set, "dap_cpdp_virtual_bass_overall_gain_set");
    LOAD_SYM(virtual_bass_slope_gain_set, "dap_cpdp_virtual_bass_slope_gain_set");
    LOAD_SYM(virtual_bass_mix_freqs_set, "dap_cpdp_virtual_bass_mix_freqs_set");
    LOAD_SYM(virtual_bass_src_freqs_set, "dap_cpdp_virtual_bass_src_freqs_set");
    LOAD_SYM(virtual_bass_subgains_set, "dap_cpdp_virtual_bass_subgains_set");
    LOAD_SYM(virtual_bass_harmgains_set, "dap_cpdp_virtual_bass_harmgains_set");
    LOAD_SYM(virtual_bass_hybgains_set, "dap_cpdp_virtual_bass_hybgains_set");
    LOAD_SYM(virtual_bass_rolloff_gain_set, "dap_cpdp_virtual_bass_rolloff_gain_set");
    LOAD_SYM(virtual_bass_blend_linear_gain_set, "dap_cpdp_virtual_bass_blend_linear_gain_set");
    LOAD_SYM(virtual_bass_mix_frequency_set, "dap_cpdp_virtual_bass_mix_frequency_set");
    LOAD_SYM(virtual_bass_compressor_tuning_set, "dap_cpdp_virtual_bass_compressor_tuning_set");

    LOAD_SYM(de_enable_set, "dap_cpdp_de_enable_set");
    LOAD_SYM(de_amount_set, "dap_cpdp_de_amount_set");
    LOAD_SYM(de_ducking_set, "dap_cpdp_de_ducking_set");
    LOAD_SYM(surround_decoder_enable_set, "dap_cpdp_surround_decoder_enable_set");
    LOAD_SYM(surround_boost_set, "dap_cpdp_surround_boost_set");
    LOAD_SYM(speaker_virtualizer_mode_set, "dap_cpdp_speaker_virtualizer_mode_set");
    LOAD_SYM(headphone_virtualizer_mode_set, "dap_cpdp_headphone_virtualizer_mode_set");
    LOAD_SYM(advanced_speaker_virtualizer_start_bin_set, "dap_cpdp_advanced_speaker_virtualizer_start_bin_set");
    LOAD_SYM(advanced_speaker_virtualizer_rendering_config_set, "dap_cpdp_advanced_speaker_virtualizer_rendering_config_set");
    LOAD_SYM(advanced_headphone_virtualizer_rendering_config_set, "dap_cpdp_advanced_headphone_virtualizer_rendering_config_set");
    LOAD_SYM(advanced_headphone_virtualizer_lr_angle_set, "dap_cpdp_advanced_headphone_virtualizer_lr_angle_set");
    LOAD_SYM(virtualizer_start_band_set, "dap_cpdp_virtualizer_start_band_set");
    LOAD_SYM(virtualizer_front_speaker_angle_set, "dap_cpdp_virtualizer_front_speaker_angle_set");
    LOAD_SYM(virtualizer_height_speaker_angle_set, "dap_cpdp_virtualizer_height_speaker_angle_set");
    LOAD_SYM(virtualizer_surround_speaker_angle_set, "dap_cpdp_virtualizer_surround_speaker_angle_set");
    LOAD_SYM(virtualizer_rear_surround_speaker_angle_set, "dap_cpdp_virtualizer_rear_surround_speaker_angle_set");
    LOAD_SYM(virtualizer_rear_height_speaker_angle_set, "dap_cpdp_virtualizer_rear_height_speaker_angle_set");
    LOAD_SYM(headphone_virtualizer_steerer_source_distance_set, "dap_cpdp_headphone_virtualizer_steerer_source_distance_set");

    LOAD_SYM(volume_leveler_enable_set, "dap_cpdp_volume_leveler_enable_set");
    LOAD_SYM(volume_leveler_amount_set, "dap_cpdp_volume_leveler_amount_set");
    LOAD_SYM(volume_leveler_in_target_set, "dap_cpdp_volume_leveler_in_target_set");
    LOAD_SYM(volume_leveler_out_target_set, "dap_cpdp_volume_leveler_out_target_set");
    LOAD_SYM(volume_leveler_compressor_enable_set, "dap_cpdp_volume_leveler_compressor_enable_set");
    LOAD_SYM(volume_modeler_enable_set, "dap_cpdp_volume_modeler_enable_set");
    LOAD_SYM(volume_modeler_calibration_set, "dap_cpdp_volume_modeler_calibration_set");
    LOAD_SYM(volmax_boost_set, "dap_cpdp_volmax_boost_set");
    LOAD_SYM(peak_limiter_peak_set, "dap_cpdp_peak_limiter_peak_set");
    LOAD_SYM(calibration_boost_set, "dap_cpdp_calibration_boost_set");
    LOAD_SYM(pregain_set, "dap_cpdp_pregain_set");
    LOAD_SYM(postgain_set, "dap_cpdp_postgain_set");

    LOAD_SYM(mi2dv_leveler_steering_enable_set, "dap_cpdp_mi2dv_leveler_steering_enable_set");
    LOAD_SYM(mi2ieq_steering_enable_set, "dap_cpdp_mi2ieq_steering_enable_set");
    LOAD_SYM(mi2dialog_enhancer_steering_enable_set, "dap_cpdp_mi2dialog_enhancer_steering_enable_set");
    LOAD_SYM(mi2surround_compressor_steering_enable_set, "dap_cpdp_mi2surround_compressor_steering_enable_set");
    LOAD_SYM(mi2adaptive_virtualizer_steering_enable_set, "dap_cpdp_mi2adaptive_virtualizer_steering_enable_set");
    LOAD_SYM(mi2virtualizer_binaural_steering_enable_set, "dap_cpdp_mi2virtualizer_binaural_steering_enable_set");
#undef LOAD_SYM

    if (!out->api.query_memory || !out->api.query_scratch || !out->api.init ||
        !out->api.prepare || !out->api.process || !out->api.output_mode_set) {
        return -1;
    }
    out->loaded = 1;
    return 0;
}

/* ---------- Lightweight dax-default.xml parser ---------- */

static const char *find_in_range(const char *start, const char *end, const char *needle) {
    size_t nlen = strlen(needle);
    if (!nlen || start + nlen > end) return NULL;
    for (const char *p = start; p <= end - nlen; p++) {
        if (p[0] == needle[0] && memcmp(p, needle, nlen) == 0) return p;
    }
    return NULL;
}

static int xml_attr_str(const char *tag_start, const char *tag_end, const char *attr, char *buf, size_t bufsz) {
    char pat[64];
    snprintf(pat, sizeof(pat), "%s=\"", attr);
    const char *p = find_in_range(tag_start, tag_end, pat);
    if (!p) return 0;
    p += strlen(pat);
    const char *q = memchr(p, '"', (size_t)(tag_end - p));
    if (!q) return 0;
    size_t n = (size_t)(q - p);
    if (n >= bufsz) n = bufsz - 1;
    memcpy(buf, p, n);
    buf[n] = '\0';
    return 1;
}

static int xml_tag_val_int(const char *start, const char *end, const char *tag, int32_t *out) {
    char pat[96];
    snprintf(pat, sizeof(pat), "<%s ", tag);
    const char *p = find_in_range(start, end, pat);
    if (!p) return 0;
    const char *gt = memchr(p, '>', (size_t)(end - p));
    if (!gt) return 0;
    char val[64];
    if (!xml_attr_str(p, gt, "value", val, sizeof(val))) return 0;
    if (strcmp(val, "true") == 0) { *out = 1; return 1; }
    if (strcmp(val, "false") == 0) { *out = 0; return 1; }
    *out = (int32_t)strtol(val, NULL, 10);
    return 1;
}

static int xml_tag_val_csv(const char *start, const char *end, const char *tag, int32_t *out, int max_n) {
    char pat[96];
    snprintf(pat, sizeof(pat), "<%s ", tag);
    const char *p = find_in_range(start, end, pat);
    if (!p) return 0;
    const char *gt = memchr(p, '>', (size_t)(end - p));
    if (!gt) return 0;
    char buf[1024];
    if (!xml_attr_str(p, gt, "value", buf, sizeof(buf))) return 0;
    int count = 0;
    const char *s = buf;
    while (*s && count < max_n) {
        char *next = NULL;
        out[count++] = (int32_t)strtol(s, &next, 10);
        if (!next || next == s) break;
        s = next;
        while (*s == ',' || *s == ' ') s++;
    }
    return count;
}

static void parse_profile_ep(const char *s, const char *e, DaxProfileEp *ep) {
    memset(ep, 0, sizeof(*ep));
    ep->ieq_preset = 2;
    ep->peak_value = 256;
    ep->volume_leveler_in_target = -256;
    ep->volume_leveler_out_target = -256;
    ep->geq_enable = 1;

    const char *inc = find_in_range(s, e, "<include ");
    if (inc) {
        const char *gt = memchr(inc, '>', (size_t)(e - inc));
        char val[32];
        if (gt && xml_attr_str(inc, gt, "ieq_preset", val, sizeof(val)))
            ep->ieq_preset = (int32_t)strtol(val, NULL, 10);
    }
    xml_tag_val_int(s, e, "ieq-enable", &ep->ieq_enable);
    xml_tag_val_int(s, e, "ieq-amount", &ep->ieq_amount);
    xml_tag_val_int(s, e, "calibration-boost", &ep->calibration_boost);
    xml_tag_val_int(s, e, "mi-dialog-enhancer-steering-enable", &ep->mi_dialog_steering);
    xml_tag_val_int(s, e, "dialog-enhancer-enable", &ep->dialog_enable);
    xml_tag_val_int(s, e, "dialog-enhancer-amount", &ep->dialog_amount);
    xml_tag_val_int(s, e, "dialog-enhancer-ducking", &ep->dialog_ducking);
    xml_tag_val_int(s, e, "mi-virtualizer-binaural-steering-enable", &ep->mi_virt_binaural);
    xml_tag_val_int(s, e, "peak-value", &ep->peak_value);
    xml_tag_val_int(s, e, "surround-decoder-enable", &ep->surround_decoder_enable);
    xml_tag_val_int(s, e, "surround-boost", &ep->surround_boost);
    xml_tag_val_int(s, e, "volmax-boost", &ep->volmax_boost);
    xml_tag_val_int(s, e, "volume-leveler-enable", &ep->volume_leveler_enable);
    xml_tag_val_int(s, e, "volume-leveler-amount", &ep->volume_leveler_amount);
    xml_tag_val_int(s, e, "volume-leveler-in-target", &ep->volume_leveler_in_target);
    xml_tag_val_int(s, e, "volume-leveler-out-target", &ep->volume_leveler_out_target);
    xml_tag_val_int(s, e, "graphic-equalizer-enable", &ep->geq_enable);
    xml_tag_val_int(s, e, "virtualizer-enable", &ep->virtualizer_enable);
    xml_tag_val_int(s, e, "virtualizer-start-band", &ep->virtualizer_start_band);
    xml_tag_val_int(s, e, "headphone-virtualizer-steerer-source-distance", &ep->hp_virt_distance);
    xml_tag_val_int(s, e, "bass-enhancer-enable", &ep->bass_enhancer_enable);
    xml_tag_val_int(s, e, "virtual-bass-process-enable", &ep->vbass_process_enable);
}

static void parse_tuning(const char *s, const char *e, DaxTuning *t) {
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < DAP_NBANDS; i++) {
        t->reg_low[i] = -192;
        t->reg_high[i] = 0;
        t->reg_iso[i] = 0;
    }
    t->bass_cutoff = 200;
    t->bass_width = 16;
    t->reg_timbre = 12;
    t->reg_dist_slope = 16;
    for (int i = 0; i < 4; i++) t->reg_stress[i] = 96;

    /* audio-optimizer-bands */
    const char *p = s;
    int idx = 0;
    while (idx < DAP_NBANDS && (p = find_in_range(p, e, "<band_optimizer ")) != NULL) {
        const char *gt = memchr(p, '>', (size_t)(e - p));
        if (!gt) break;
        char v[32];
        if (xml_attr_str(p, gt, "gain_left", v, sizeof(v))) t->opt_l[idx] = (int32_t)strtol(v, NULL, 10);
        if (xml_attr_str(p, gt, "gain_right", v, sizeof(v))) t->opt_r[idx] = (int32_t)strtol(v, NULL, 10);
        idx++;
        p = gt + 1;
    }

    /* regulator-tuning */
    p = s; idx = 0;
    while (idx < DAP_NBANDS && (p = find_in_range(p, e, "<band_regulator ")) != NULL) {
        const char *gt = memchr(p, '>', (size_t)(e - p));
        if (!gt) break;
        char v[32];
        if (xml_attr_str(p, gt, "threshold_low", v, sizeof(v))) t->reg_low[idx] = (int32_t)strtol(v, NULL, 10);
        if (xml_attr_str(p, gt, "threshold_high", v, sizeof(v))) t->reg_high[idx] = (int32_t)strtol(v, NULL, 10);
        if (xml_attr_str(p, gt, "isolated_band", v, sizeof(v))) t->reg_iso[idx] = (strcmp(v, "true") == 0) ? 1 : 0;
        idx++;
        p = gt + 1;
    }

    xml_tag_val_int(s, e, "audio-optimizer-enable", &t->opt_enable);
    xml_tag_val_int(s, e, "regulator-enable", &t->reg_enable);
    xml_tag_val_int(s, e, "regulator-speaker-dist-enable", &t->reg_spk_dist_enable);
    xml_tag_val_int(s, e, "regulator-sibilance-suppress-enable", &t->reg_sib_enable);
    xml_tag_val_csv(s, e, "regulator-sibilance-suppress-amounts-left", t->reg_sib_l, 6);
    xml_tag_val_csv(s, e, "regulator-sibilance-suppress-amounts-right", t->reg_sib_r, 6);
    xml_tag_val_int(s, e, "regulator-overdrive", &t->reg_overdrive);
    xml_tag_val_int(s, e, "regulator-timbre-preservation", &t->reg_timbre);
    xml_tag_val_csv(s, e, "regulator-stress-amount", t->reg_stress, 4);
    xml_tag_val_int(s, e, "regulator-distortion-slope", &t->reg_dist_slope);

    xml_tag_val_int(s, e, "bass-enhancer-boost", &t->bass_boost);
    xml_tag_val_int(s, e, "bass-enhancer-cutoff-frequency", &t->bass_cutoff);
    xml_tag_val_int(s, e, "bass-enhancer-width", &t->bass_width);

    xml_tag_val_int(s, e, "speaker-virtualizer-mode", &t->spk_virt_mode);
    xml_tag_val_int(s, e, "advanced-speaker-virtualizer-start-bin", &t->spk_virt_start_bin);
    xml_tag_val_csv(s, e, "advanced-speaker-virtualizer-rendering-config", t->spk_virt_cfg, 8);
    xml_tag_val_int(s, e, "virtualizer-front-speaker-angle", &t->virt_front_angle);
    xml_tag_val_int(s, e, "virtualizer-height-speaker-angle", &t->virt_height_angle);
    xml_tag_val_int(s, e, "virtualizer-surround-speaker-angle", &t->virt_surr_angle);
    xml_tag_val_int(s, e, "virtualizer-rear-surround-speaker-angle", &t->virt_rear_surr_angle);
    xml_tag_val_int(s, e, "virtualizer-rear-height-speaker-angle", &t->virt_rear_height_angle);

    xml_tag_val_int(s, e, "virtual-bass-mode", &t->vb_mode);
    xml_tag_val_int(s, e, "virtual-bass-overall-gain", &t->vb_overall_gain);
    xml_tag_val_int(s, e, "virtual-bass-slope-gain", &t->vb_slope_gain);
    xml_tag_val_int(s, e, "virtual-bass-rolloff-gain", &t->vb_rolloff_gain);
    xml_tag_val_int(s, e, "virtual-bass-blend-linear-gain", &t->vb_blend_linear_gain);
    xml_tag_val_csv(s, e, "virtual-bass-harmgains", t->vb_harmgains, 4);
    xml_tag_val_csv(s, e, "virtual-bass-hybgains", t->vb_hybgains, 6);
    xml_tag_val_csv(s, e, "virtual-bass-compressor-tuning", t->vb_comp, 7);

    int32_t mfreq[2] = {100, 1500};
    if (xml_tag_val_csv(s, e, "virtual-bass-mix-frequency", mfreq, 2) == 2) {
        t->vb_mix_freq_low = mfreq[0];
        t->vb_mix_freq_high = mfreq[1];
    }

    const char *tag = find_in_range(s, e, "<virtual-bass-mix-freqs ");
    if (tag) {
        const char *gt = memchr(tag, '>', (size_t)(e - tag));
        char v[32];
        if (gt && xml_attr_str(tag, gt, "frequency_low", v, sizeof(v))) t->vb_mix_low = (int32_t)strtol(v, NULL, 10);
        if (gt && xml_attr_str(tag, gt, "frequency_high", v, sizeof(v))) t->vb_mix_high = (int32_t)strtol(v, NULL, 10);
    }
    tag = find_in_range(s, e, "<virtual-bass-src-freqs ");
    if (tag) {
        const char *gt = memchr(tag, '>', (size_t)(e - tag));
        char v[32];
        if (gt && xml_attr_str(tag, gt, "frequency_low", v, sizeof(v))) t->vb_src_low = (int32_t)strtol(v, NULL, 10);
        if (gt && xml_attr_str(tag, gt, "frequency_high", v, sizeof(v))) t->vb_src_high = (int32_t)strtol(v, NULL, 10);
    }
    tag = find_in_range(s, e, "<virtual-bass-subgains ");
    if (tag) {
        const char *gt = memchr(tag, '>', (size_t)(e - tag));
        char v[32];
        if (gt && xml_attr_str(tag, gt, "harmonic_2", v, sizeof(v))) t->vb_subgains[0] = (int32_t)strtol(v, NULL, 10);
        if (gt && xml_attr_str(tag, gt, "harmonic_3", v, sizeof(v))) t->vb_subgains[1] = (int32_t)strtol(v, NULL, 10);
        if (gt && xml_attr_str(tag, gt, "harmonic_4", v, sizeof(v))) t->vb_subgains[2] = (int32_t)strtol(v, NULL, 10);
    }

    xml_tag_val_int(s, e, "bass-mbdrc-enable", &t->mbdrc_enable);
    xml_tag_val_csv(s, e, "bass-mbdrc-tuning", t->mbdrc, 80);
    xml_tag_val_int(s, e, "volume-modeler-calibration", &t->vol_modeler_cal);
    xml_tag_val_int(s, e, "volume-leveler-compressor-enable", &t->vol_leveler_comp_enable);
}

static int load_dax_xml(const char *path, DaxXml *xml) {
    memset(xml, 0, sizeof(*xml));
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); return -1; }
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return -1; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    const char *end = buf + got;

    /* 1. IEQ presets (id=1 detailed, id=2 balanced, id=3 warm) */
    const char *p = buf;
    while ((p = find_in_range(p, end, "<preset ")) != NULL) {
        const char *gt = memchr(p, '>', (size_t)(end - p));
        const char *close = find_in_range(p, end, "</preset>");
        if (!gt || !close) break;
        char type[32] = {0}, id_s[16] = {0};
        xml_attr_str(p, gt, "type", type, sizeof(type));
        xml_attr_str(p, gt, "id", id_s, sizeof(id_s));
        if (strcmp(type, "ieq") == 0) {
            int id = atoi(id_s);
            if (id >= 1 && id <= 3) {
                const char *bp = gt + 1;
                int bidx = 0;
                while (bidx < DAP_NBANDS && (bp = find_in_range(bp, close, "<band_ieq ")) != NULL) {
                    const char *bgt = memchr(bp, '>', (size_t)(close - bp));
                    if (!bgt) break;
                    char v[32];
                    if (xml_attr_str(bp, bgt, "target", v, sizeof(v)))
                        xml->ieq[id][bidx] = (int32_t)strtol(v, NULL, 10);
                    bidx++;
                    bp = bgt + 1;
                }
            }
        }
        p = close + 9;
    }

    /* 2. Profiles: map XML id -> our index (0=Dyn, 1=Movie, 2=Music, 3=Game(8), 4=Voice(3), 5=Spatial(4)) */
    static const int xml_id_to_slot[9] = { 0, 1, 2, 4, 5, -1, -1, -1, 3 };
    p = buf;
    while ((p = find_in_range(p, end, "<profile ")) != NULL) {
        const char *gt = memchr(p, '>', (size_t)(end - p));
        const char *close = find_in_range(p, end, "</profile>");
        if (!gt || !close) break;
        char id_s[16] = {0};
        xml_attr_str(p, gt, "id", id_s, sizeof(id_s));
        int pid = atoi(id_s);
        if (pid >= 0 && pid <= 8 && xml_id_to_slot[pid] >= 0) {
            DaxProfile *prof = &xml->profiles[xml_id_to_slot[pid]];
            const char *first_ep = find_in_range(gt + 1, close, "<endpoint_type ");
            const char *hdr_end = first_ep ? first_ep : close;
            xml_tag_val_int(gt + 1, hdr_end, "mi-dv-leveler-steering-enable", &prof->mi_dv_leveler);
            xml_tag_val_int(gt + 1, hdr_end, "mi-ieq-steering-enable", &prof->mi_ieq);
            xml_tag_val_int(gt + 1, hdr_end, "mi-surround-compressor-steering-enable", &prof->mi_surround_comp);
            xml_tag_val_int(gt + 1, hdr_end, "mi-adaptive-virtualizer-steering-enable", &prof->mi_adaptive_virt);
            xml_tag_val_int(gt + 1, hdr_end, "volume-modeler-enable", &prof->volume_modeler_enable);
            xml_tag_val_int(gt + 1, hdr_end, "headphone-virtualizer-mode", &prof->hp_virt_mode);
            xml_tag_val_int(gt + 1, hdr_end, "advanced-headphone-virtualizer-lr-angle", &prof->hp_virt_lr_angle);
            xml_tag_val_csv(gt + 1, hdr_end, "advanced-headphone-virtualizer-rendering-config", prof->hp_virt_cfg, 8);

            const char *ep_p = gt + 1;
            while ((ep_p = find_in_range(ep_p, close, "<endpoint_type ")) != NULL) {
                const char *egt = memchr(ep_p, '>', (size_t)(close - ep_p));
                const char *eclose = find_in_range(ep_p, close, "</endpoint_type>");
                if (!egt || !eclose) break;
                char eid[32] = {0};
                xml_attr_str(ep_p, egt, "id", eid, sizeof(eid));
                int eslot = -1;
                if (strcmp(eid, "speaker") == 0) eslot = 0;
                else if (strcmp(eid, "headphone") == 0) eslot = 1;
                else if (strcmp(eid, "other") == 0) eslot = 2;
                if (eslot >= 0) parse_profile_ep(egt + 1, eclose, &prof->ep[eslot]);
                ep_p = eclose + 16;
            }
        }
        p = close + 10;
    }

    /* 3. Device tunings: speaker_landscape(0), headphone(1), unknown(2) */
    p = buf;
    while ((p = find_in_range(p, end, "<tuning ")) != NULL) {
        const char *gt = memchr(p, '>', (size_t)(end - p));
        const char *close = find_in_range(p, end, "</tuning>");
        if (!gt || !close) break;
        char tname[64] = {0};
        xml_attr_str(p, gt, "name", tname, sizeof(tname));
        int tslot = -1;
        if (strcmp(tname, "speaker_landscape") == 0) tslot = 0;
        else if (strcmp(tname, "headphone") == 0) tslot = 1;
        else if (strcmp(tname, "unknown") == 0) tslot = 2;
        if (tslot >= 0) parse_tuning(gt + 1, close, &xml->tunings[tslot]);
        p = close + 9;
    }

    free(buf);
    xml->loaded = 1;
    return 0;
}

static int ensure_backend_loaded(void) {
    pthread_mutex_lock(&g_loader_lock);
    if (!g_elf.loaded) {
        const char *lib_path = getenv("LAPIS_SWDAP_LIB");
        if (!lib_path || !*lib_path) lib_path = DEFAULT_SWDAP_LIB;
        if (load_swdap_elf(lib_path, &g_elf) < 0) {
            pthread_mutex_unlock(&g_loader_lock);
            return -1;
        }
    }
    if (!g_xml.loaded) {
        const char *xml_path = getenv("LAPIS_SWDAP_XML");
        if (!xml_path || !*xml_path) xml_path = DEFAULT_SWDAP_XML;
        if (load_dax_xml(xml_path, &g_xml) < 0) {
            pthread_mutex_unlock(&g_loader_lock);
            return -1;
        }
    }
    pthread_mutex_unlock(&g_loader_lock);
    return 0;
}

/* ---------- LADSPA Plugin Instance ---------- */

enum {
    PORT_IN_L = 0,
    PORT_IN_R,
    PORT_OUT_L,
    PORT_OUT_R,
    PORT_ENABLED,
    PORT_ENDPOINT,
    PORT_PROFILE,
    PORT_IEQ_MODE,
    PORT_VBASS,
    PORT_DIALOG,
    PORT_SURROUND,
    PORT_LEVELER,
    PORT_VOLMAX,
    PORT_OUT_GAIN_DB,
    PORT_GEQ_BASE,       /* 14 .. 33 (20 bands) */
    PORT_LATENCY = PORT_GEQ_BASE + DAP_NBANDS,
    PORT_COUNT
};

typedef struct {
    LADSPA_Data *ports[PORT_COUNT];
    unsigned long sample_rate;
    void *mem;
    void *scratch;
    void *state;

    /* 256-sample block accumulator for arbitrary PipeWire quantum sizes */
    float in_l[DAP_BLOCK_FRAMES];
    float in_r[DAP_BLOCK_FRAMES];
    float out_l[DAP_BLOCK_FRAMES];
    float out_r[DAP_BLOCK_FRAMES];
    float dry_l[DAP_LATENCY_FRAMES];
    float dry_r[DAP_LATENCY_FRAMES];
    unsigned dry_pos;
    int wet_valid;
    unsigned fill;

    /* Smooth click-free bypass crossfade & output gain */
    float mix;
    float gain_lin;
    float wet_makeup_lin;

    /* Cached integer control state to avoid redundant dap_cpdp_*_set() calls */
    int last_endpoint;
    int last_profile;
    int last_ieq;
    int last_vbass;
    int last_dialog;
    int last_surround;
    int last_leveler;
    int last_volmax;
    int32_t last_geq[DAP_NBANDS];
    int initialized;
} SwdapInst;

static int clamp_int(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static void apply_endpoint_tuning(SwdapInst *inst, int ep_idx) {
    const DapApi *a = &g_elf.api;
    const DaxTuning *t = &g_xml.tunings[ep_idx];
    void *st = inst->state;

    /* Output mode 1 = 2-channel stereo */
    a->output_mode_set(st, 1, 2, NULL);

    if (a->audio_optimizer_enable_set) a->audio_optimizer_enable_set(st, t->opt_enable);
    if (a->audio_optimizer_bands_set) {
        static const int32_t zeros[DAP_NBANDS] = {0};
        const int32_t *ch_ptrs[12] = {
            t->opt_l, t->opt_r, zeros, zeros, zeros, zeros,
            zeros, zeros, zeros, zeros, zeros, zeros
        };
        a->audio_optimizer_bands_set(st, DAP_NBANDS, DAP_BAND_FREQS, ch_ptrs);
    }

    if (a->regulator_enable_set) a->regulator_enable_set(st, t->reg_enable);
    if (a->regulator_tuning_set)
        a->regulator_tuning_set(st, DAP_NBANDS, DAP_BAND_FREQS, t->reg_low, t->reg_high, t->reg_iso);
    /* Stock speaker-distortion mode in regulator crushes 500-1688 Hz to -24..-35 dBFS
     * when pregain isn't tied to Android's PregainSynchronizer and excites strong
     * 64-band QMF aliasing (+/-750 Hz, -45 dB at 1 kHz). Keep regulator & sibilance
     * suppression active, but disable speaker-distortion overdrive modulation. */
    if (a->regulator_speaker_distortion_enable_set)
        a->regulator_speaker_distortion_enable_set(st, 0);
    if (a->regulator_sibilance_suppress_enable_set)
        a->regulator_sibilance_suppress_enable_set(st, t->reg_sib_enable);
    if (a->regulator_sibilance_suppress_amounts_set) {
        const int32_t *sib_ptrs[2] = { t->reg_sib_l, t->reg_sib_r };
        a->regulator_sibilance_suppress_amounts_set(st, 2, sib_ptrs);
    }
    if (a->regulator_overdrive_set) a->regulator_overdrive_set(st, t->reg_overdrive);
    if (a->regulator_timbre_preservation_set) a->regulator_timbre_preservation_set(st, t->reg_timbre);
    if (a->regulator_stress_amount_set) a->regulator_stress_amount_set(st, 4, t->reg_stress);
    if (a->regulator_distortion_slope_set) a->regulator_distortion_slope_set(st, t->reg_dist_slope);

    if (a->bass_enhancer_boost_set) a->bass_enhancer_boost_set(st, t->bass_boost);
    if (a->bass_enhancer_cutoff_frequency_set) a->bass_enhancer_cutoff_frequency_set(st, t->bass_cutoff);
    if (a->bass_enhancer_width_set) a->bass_enhancer_width_set(st, t->bass_width);

    if (a->bass_mbdrc_enable_set) a->bass_mbdrc_enable_set(st, t->mbdrc_enable);
    if (a->bass_mbdrc_tuning_set) {
        const int32_t *mb_ptrs[8];
        for (int i = 0; i < 8; i++) mb_ptrs[i] = &t->mbdrc[i * 10];
        a->bass_mbdrc_tuning_set(st, mb_ptrs);
    }

    if (a->virtual_bass_slope_gain_set) a->virtual_bass_slope_gain_set(st, t->vb_slope_gain);
    if (a->virtual_bass_mix_freqs_set) a->virtual_bass_mix_freqs_set(st, t->vb_mix_low, t->vb_mix_high);
    if (a->virtual_bass_src_freqs_set) a->virtual_bass_src_freqs_set(st, t->vb_src_low, t->vb_src_high);
    if (a->virtual_bass_subgains_set) a->virtual_bass_subgains_set(st, 3, t->vb_subgains);
    if (a->virtual_bass_harmgains_set) a->virtual_bass_harmgains_set(st, 4, t->vb_harmgains);
    if (a->virtual_bass_hybgains_set) a->virtual_bass_hybgains_set(st, 6, t->vb_hybgains);
    if (a->virtual_bass_rolloff_gain_set) a->virtual_bass_rolloff_gain_set(st, t->vb_rolloff_gain);
    if (a->virtual_bass_blend_linear_gain_set) a->virtual_bass_blend_linear_gain_set(st, t->vb_blend_linear_gain);
    if (a->virtual_bass_mix_frequency_set) a->virtual_bass_mix_frequency_set(st, t->vb_mix_freq_low, t->vb_mix_freq_high);
    if (a->virtual_bass_compressor_tuning_set) a->virtual_bass_compressor_tuning_set(st, t->vb_comp);

    if (a->advanced_speaker_virtualizer_start_bin_set)
        a->advanced_speaker_virtualizer_start_bin_set(st, t->spk_virt_start_bin);
    if (a->advanced_speaker_virtualizer_rendering_config_set)
        a->advanced_speaker_virtualizer_rendering_config_set(st, t->spk_virt_cfg);
    if (a->virtualizer_front_speaker_angle_set) a->virtualizer_front_speaker_angle_set(st, t->virt_front_angle);
    if (a->virtualizer_height_speaker_angle_set) a->virtualizer_height_speaker_angle_set(st, t->virt_height_angle);
    if (a->virtualizer_surround_speaker_angle_set) a->virtualizer_surround_speaker_angle_set(st, t->virt_surr_angle);
    if (a->virtualizer_rear_surround_speaker_angle_set) a->virtualizer_rear_surround_speaker_angle_set(st, t->virt_rear_surr_angle);
    if (a->virtualizer_rear_height_speaker_angle_set) a->virtualizer_rear_height_speaker_angle_set(st, t->virt_rear_height_angle);

    if (a->volume_modeler_calibration_set) a->volume_modeler_calibration_set(st, t->vol_modeler_cal);
    if (a->volume_leveler_compressor_enable_set) a->volume_leveler_compressor_enable_set(st, t->vol_leveler_comp_enable);
    if (a->pregain_set) a->pregain_set(st, 0);
    if (a->postgain_set) a->postgain_set(st, 0);
}

static void apply_profile_and_overrides(
    SwdapInst *inst, int ep_idx, int prof_idx,
    int ieq_ov, int vbass_ov, int dialog_ov, int surround_ov, int leveler_ov, int volmax_on)
{
    const DapApi *a = &g_elf.api;
    const DaxProfile *pr = &g_xml.profiles[prof_idx];
    const DaxProfileEp *pep = &pr->ep[ep_idx];
    const DaxTuning *t = &g_xml.tunings[ep_idx];
    void *st = inst->state;

    /* An explicit zero means plain stereo, including any adaptive paths. */
    const int spatial = surround_ov != 0;

    /* Media Intelligence adaptive steering */
    if (a->mi2dv_leveler_steering_enable_set) a->mi2dv_leveler_steering_enable_set(st, pr->mi_dv_leveler);
    if (a->mi2ieq_steering_enable_set) a->mi2ieq_steering_enable_set(st, pr->mi_ieq);
    if (a->mi2surround_compressor_steering_enable_set) a->mi2surround_compressor_steering_enable_set(st, spatial ? pr->mi_surround_comp : 0);
    if (a->mi2adaptive_virtualizer_steering_enable_set) a->mi2adaptive_virtualizer_steering_enable_set(st, spatial ? pr->mi_adaptive_virt : 0);
    if (a->mi2dialog_enhancer_steering_enable_set) a->mi2dialog_enhancer_steering_enable_set(st, pep->mi_dialog_steering);
    if (a->mi2virtualizer_binaural_steering_enable_set) a->mi2virtualizer_binaural_steering_enable_set(st, spatial ? pep->mi_virt_binaural : 0);
    if (a->volume_modeler_enable_set) a->volume_modeler_enable_set(st, pr->volume_modeler_enable);

    /* Virtualizer mode & rendering config */
    int virt_on = (surround_ov >= 0) ? (surround_ov > 0 ? 1 : 0) : pep->virtualizer_enable;
    int surround_boost = (surround_ov >= 0) ? clamp_int(surround_ov, 0, 256) : pep->surround_boost;
    if (ep_idx == 0) {
        /* Speaker */
        if (a->headphone_virtualizer_mode_set) a->headphone_virtualizer_mode_set(st, 0);
        if (a->speaker_virtualizer_mode_set)
            a->speaker_virtualizer_mode_set(st, virt_on ? t->spk_virt_mode : 0);
    } else if (ep_idx == 1) {
        /* Headphone */
        if (a->speaker_virtualizer_mode_set) a->speaker_virtualizer_mode_set(st, 0);
        if (a->advanced_headphone_virtualizer_rendering_config_set)
            a->advanced_headphone_virtualizer_rendering_config_set(st, pr->hp_virt_cfg);
        if (a->advanced_headphone_virtualizer_lr_angle_set)
            a->advanced_headphone_virtualizer_lr_angle_set(st, pr->hp_virt_lr_angle);
        if (a->headphone_virtualizer_steerer_source_distance_set)
            a->headphone_virtualizer_steerer_source_distance_set(st, pep->hp_virt_distance);
        if (a->headphone_virtualizer_mode_set)
            a->headphone_virtualizer_mode_set(st, virt_on ? pr->hp_virt_mode : 0);
    } else {
        /* Other / External */
        if (a->speaker_virtualizer_mode_set)
            a->speaker_virtualizer_mode_set(st, virt_on ? t->spk_virt_mode : 0);
        if (a->headphone_virtualizer_mode_set) a->headphone_virtualizer_mode_set(st, 0);
    }
    if (a->virtualizer_start_band_set) a->virtualizer_start_band_set(st, pep->virtualizer_start_band);
    if (a->surround_decoder_enable_set) a->surround_decoder_enable_set(st, spatial ? pep->surround_decoder_enable : 0);
    if (a->surround_boost_set) a->surround_boost_set(st, surround_boost);

    /* Bass enhancer & Virtual Bass */
    if (a->bass_enhancer_enable_set) a->bass_enhancer_enable_set(st, pep->bass_enhancer_enable);
    if (vbass_ov < 0) {
        /* Profile default */
        if (a->virtual_bass_mode_set)
            a->virtual_bass_mode_set(st, pep->vbass_process_enable ? t->vb_mode : 0);
        if (a->virtual_bass_overall_gain_set)
            a->virtual_bass_overall_gain_set(st, t->vb_overall_gain);
    } else if (vbass_ov == 0) {
        if (a->virtual_bass_mode_set) a->virtual_bass_mode_set(st, 0);
    } else {
        /* 1..100 -> overall gain -16 dB (-256) .. 0 dB (0) */
        int32_t vb_gain = (int32_t)lroundf(-256.0f * (1.0f - (float)clamp_int(vbass_ov, 1, 100) / 100.0f));
        if (a->virtual_bass_mode_set) a->virtual_bass_mode_set(st, t->vb_mode ? t->vb_mode : 3);
        if (a->virtual_bass_overall_gain_set) a->virtual_bass_overall_gain_set(st, vb_gain);
    }

    /* Dialogue enhancer */
    if (dialog_ov < 0) {
        if (a->de_enable_set) a->de_enable_set(st, pep->dialog_enable);
        if (a->de_amount_set) a->de_amount_set(st, pep->dialog_amount);
    } else {
        if (a->de_enable_set) a->de_enable_set(st, dialog_ov > 0 ? 1 : 0);
        if (a->de_amount_set) a->de_amount_set(st, clamp_int(dialog_ov, 0, 16));
    }
    if (a->de_ducking_set) a->de_ducking_set(st, pep->dialog_ducking);

    /* Intelligent EQ */
    int ieq_en = (ieq_ov < 0) ? pep->ieq_enable : (ieq_ov > 0 ? 1 : 0);
    int ieq_id = (ieq_ov > 0 && ieq_ov <= 3) ? ieq_ov : pep->ieq_preset;
    if (ieq_id < 1 || ieq_id > 3) ieq_id = 2;
    if (a->ieq_enable_set) a->ieq_enable_set(st, ieq_en);
    if (a->ieq_amount_set) a->ieq_amount_set(st, pep->ieq_amount ? pep->ieq_amount : 6);
    if (a->ieq_bands_set) a->ieq_bands_set(st, DAP_NBANDS, DAP_BAND_FREQS, g_xml.ieq[ieq_id]);

    /* Volume leveler & Volmax: replicate stock dax-default.xml behavior.
     * Every stock speaker profile enables the volume leveler (amount 0)
     * and applies its full volmax-boost (+2..+8 dB by profile). At max
     * system volume Android's PregainSynchronizer yields pregain=postgain=0
     * (pregain_dB = 20*log10(volume_ratio), clamped to <= 0), which is also
     * our operating point: PipeWire feeds this filter at full level and the
     * user volume is applied downstream at the ALSA sink. The previous
     * bounded wet-makeup substitute (+2.0..+3.5 dB, leveler disabled) erased
     * most of the per-profile volmax differences (+8 dB Movie/Game vs
     * +2 dB Voice/Spatial), making profile switching nearly inaudible.
     * Only an explicit leveler=off override disables leveler+volmax. */
    int lvl_amt = 0;
    int lvl_en = 1;
    if (leveler_ov == 0) {
        lvl_en = 0;
    } else if (leveler_ov > 0) {
        lvl_amt = clamp_int(leveler_ov, 0, 10);
    } else {
        lvl_amt = pep->volume_leveler_amount;
    }
    if (a->volume_leveler_enable_set) a->volume_leveler_enable_set(st, lvl_en);
    if (a->volume_leveler_amount_set) a->volume_leveler_amount_set(st, lvl_amt);
    if (a->volume_leveler_in_target_set) a->volume_leveler_in_target_set(st, pep->volume_leveler_in_target);
    if (a->volume_leveler_out_target_set) a->volume_leveler_out_target_set(st, pep->volume_leveler_out_target);
    if (a->volmax_boost_set) {
        int32_t vmx = (volmax_on && lvl_en) ? pep->volmax_boost : 0;
        a->volmax_boost_set(st, vmx);
    }
    inst->wet_makeup_lin = 1.0f;
    if (a->peak_limiter_peak_set) a->peak_limiter_peak_set(st, pep->peak_value);
    if (a->calibration_boost_set) a->calibration_boost_set(st, pep->calibration_boost);
    if (a->graphic_equalizer_enable_set) a->graphic_equalizer_enable_set(st, 1);
}

static LADSPA_Handle swdap_instantiate(const LADSPA_Descriptor *desc, unsigned long sample_rate) {
    (void)desc;
    if (ensure_backend_loaded() < 0) return NULL;

    SwdapInst *inst = calloc(1, sizeof(*inst));
    if (!inst) return NULL;
    /* The bundled engine crashes processing 96 kHz with 256-frame blocks.
     * Leave unsupported rates in direct passthrough. */
    inst->sample_rate = sample_rate;
    if (sample_rate != 44100 && sample_rate != 48000 && sample_rate != 32000)
        return inst;

    dap_cpdp_init_info info = {
        .sample_rate = inst->sample_rate,
        .mi_enable = 1,
        .mode_flag = 19,
        .license_str = "full\n3608723181,0\n",
        .license_size = 0,
        .f40 = 0,
        .f44 = 1,
        .vbass_enable = 1,
        .max_ch = 12,
        .f56 = 0,
    };
    size_t mem_sz = g_elf.api.query_memory(&info);
    size_t scr_sz = g_elf.api.query_scratch(&info);
    if (!mem_sz || !scr_sz) { free(inst); return NULL; }

    inst->mem = aligned_alloc(64, (mem_sz + 63) & ~63UL);
    inst->scratch = aligned_alloc(64, (scr_sz + 63) & ~63UL);
    if (!inst->mem || !inst->scratch) {
        free(inst->mem);
        free(inst->scratch);
        free(inst);
        return NULL;
    }
    memset(inst->mem, 0, mem_sz);
    memset(inst->scratch, 0, scr_sz);
    inst->state = g_elf.api.init(&info, inst->mem);
    if (!inst->state) {
        free(inst->mem);
        free(inst->scratch);
        free(inst);
        return NULL;
    }

    inst->last_endpoint = 0;
    inst->last_profile = 0;
    inst->last_ieq = -1;
    inst->last_vbass = -1;
    inst->last_dialog = -1;
    inst->last_surround = -1;
    inst->last_leveler = -1;
    inst->last_volmax = 1;
    inst->mix = 1.0f;
    inst->gain_lin = 1.0f; /* 0 dB default until port read */
    inst->wet_makeup_lin = 1.0f;
    /* Pre-warm default speaker Dynamic tuning off the RT audio thread so the
     * first audio quantum starts with zero xruns. */
    apply_endpoint_tuning(inst, 0);
    apply_profile_and_overrides(inst, 0, 0, -1, -1, -1, -1, -1, 1);
    inst->initialized = 1;
    return inst;
}

static void swdap_connect_port(LADSPA_Handle h, unsigned long port, LADSPA_Data *data) {
    SwdapInst *inst = (SwdapInst *)h;
    if (port < PORT_COUNT) inst->ports[port] = data;
}

static void swdap_activate(LADSPA_Handle h) {
    SwdapInst *inst = (SwdapInst *)h;
    memset(inst->in_l, 0, sizeof(inst->in_l));
    memset(inst->in_r, 0, sizeof(inst->in_r));
    memset(inst->out_l, 0, sizeof(inst->out_l));
    memset(inst->out_r, 0, sizeof(inst->out_r));
    memset(inst->dry_l, 0, sizeof(inst->dry_l));
    memset(inst->dry_r, 0, sizeof(inst->dry_r));
    inst->dry_pos = 0;
    inst->wet_valid = 0;
    inst->fill = 0;
}

static void sync_controls(SwdapInst *inst) {
    int ep = inst->ports[PORT_ENDPOINT] ? clamp_int((int)lroundf(*inst->ports[PORT_ENDPOINT]), 0, 2) : 0;
    int pr = inst->ports[PORT_PROFILE]  ? clamp_int((int)lroundf(*inst->ports[PORT_PROFILE]), 0, NUM_PROFILES - 1) : 0;
    int ieq = inst->ports[PORT_IEQ_MODE] ? clamp_int((int)lroundf(*inst->ports[PORT_IEQ_MODE]), -1, 3) : -1;
    int vb  = inst->ports[PORT_VBASS]    ? clamp_int((int)lroundf(*inst->ports[PORT_VBASS]), -1, 100) : -1;
    int dlg = inst->ports[PORT_DIALOG]   ? clamp_int((int)lroundf(*inst->ports[PORT_DIALOG]), -1, 16) : -1;
    int sur = inst->ports[PORT_SURROUND] ? clamp_int((int)lroundf(*inst->ports[PORT_SURROUND]), -1, 256) : -1;
    int lvl = inst->ports[PORT_LEVELER]  ? clamp_int((int)lroundf(*inst->ports[PORT_LEVELER]), -1, 10) : -1;
    int vmx = inst->ports[PORT_VOLMAX]   ? ((*inst->ports[PORT_VOLMAX] >= 0.5f) ? 1 : 0) : 1;

    int ep_changed = (!inst->initialized || ep != inst->last_endpoint);
    if (ep_changed) {
        apply_endpoint_tuning(inst, ep);
        inst->last_endpoint = ep;
    }
    if (ep_changed || pr != inst->last_profile || ieq != inst->last_ieq ||
        vb != inst->last_vbass || dlg != inst->last_dialog ||
        sur != inst->last_surround || lvl != inst->last_leveler || vmx != inst->last_volmax) {
        apply_profile_and_overrides(inst, ep, pr, ieq, vb, dlg, sur, lvl, vmx);
        inst->last_profile = pr;
        inst->last_ieq = ieq;
        inst->last_vbass = vb;
        inst->last_dialog = dlg;
        inst->last_surround = sur;
        inst->last_leveler = lvl;
        inst->last_volmax = vmx;
    }

    int32_t geq[DAP_NBANDS];
    int geq_changed = !inst->initialized;
    for (int i = 0; i < DAP_NBANDS; i++) {
        int32_t g = inst->ports[PORT_GEQ_BASE + i]
                    ? clamp_int((int)lroundf(*inst->ports[PORT_GEQ_BASE + i]), -160, 160) : 0;
        geq[i] = g;
        if (g != inst->last_geq[i]) geq_changed = 1;
    }
    if (geq_changed) {
        if (g_elf.api.graphic_equalizer_bands_set)
            g_elf.api.graphic_equalizer_bands_set(inst->state, DAP_NBANDS, DAP_BAND_FREQS, geq);
        memcpy(inst->last_geq, geq, sizeof(geq));
    }
    inst->initialized = 1;
}

static void process_one_block(SwdapInst *inst) {
    float tmp_l[DAP_BLOCK_FRAMES], tmp_r[DAP_BLOCK_FRAMES];
    void *in_ptrs[2]  = { inst->in_l, inst->in_r };
    void *out_ptrs[2] = { tmp_l, tmp_r };
    dlb_buffer in_buf  = { .nchannel = 2, .nstride = 1, .data_type = 7, .ppdata = in_ptrs };
    dlb_buffer out_buf = { .nchannel = 2, .nstride = 1, .data_type = 7, .ppdata = out_ptrs };

    int out_ch = g_elf.api.prepare(inst->state, 1, &in_buf, 0x22, NULL, NULL, NULL, NULL, NULL, 0, 0);
    inst->wet_valid = out_ch == 2;
    if (inst->wet_valid) {
        (void)g_elf.api.process(inst->state, &out_buf, inst->scratch);
        memcpy(inst->out_l, tmp_l, sizeof(inst->out_l));
        memcpy(inst->out_r, tmp_r, sizeof(inst->out_r));
    }
}

static void swdap_run(LADSPA_Handle h, unsigned long nframes) {
    SwdapInst *inst = (SwdapInst *)h;
    if (inst->ports[PORT_LATENCY]) *inst->ports[PORT_LATENCY] = inst->state ? DAP_LATENCY_FRAMES : 0;

    const LADSPA_Data *src_l = inst->ports[PORT_IN_L];
    const LADSPA_Data *src_r = inst->ports[PORT_IN_R];
    LADSPA_Data *dst_l = inst->ports[PORT_OUT_L];
    LADSPA_Data *dst_r = inst->ports[PORT_OUT_R];
    if (!src_l || !src_r || !dst_l || !dst_r) return;

    if (!inst->state) {
        memmove(dst_l, src_l, nframes * sizeof(*dst_l));
        memmove(dst_r, src_r, nframes * sizeof(*dst_r));
        return;
    }
    sync_controls(inst);

    float target_mix = (inst->ports[PORT_ENABLED] && *inst->ports[PORT_ENABLED] < 0.5f) ? 0.0f : 1.0f;
    float out_db = inst->ports[PORT_OUT_GAIN_DB] ? *inst->ports[PORT_OUT_GAIN_DB] : 0.0f;
    if (out_db < -24.0f) out_db = -24.0f;
    if (out_db > 6.0f) out_db = 6.0f;
    float target_gain = powf(10.0f, out_db / 20.0f);

    /* ~15 ms smoothing coefficient at 48 kHz */
    const float alpha = 1.0f / 720.0f;
    float mix = inst->mix;
    float gain = inst->gain_lin;

    for (unsigned long i = 0; i < nframes; i++) {
        unsigned pos = inst->fill;
        unsigned d = inst->dry_pos;
        float dl = inst->dry_l[d];
        float dr = inst->dry_r[d];
        float wl = inst->wet_valid ? inst->out_l[pos] * inst->wet_makeup_lin : dl;
        float wr = inst->wet_valid ? inst->out_r[pos] * inst->wet_makeup_lin : dr;
        inst->dry_l[d] = src_l[i];
        inst->dry_r[d] = src_r[i];
        inst->dry_pos = (d + 1) % DAP_LATENCY_FRAMES;

        inst->in_l[pos] = src_l[i];
        inst->in_r[pos] = src_r[i];

        mix += (target_mix - mix) * alpha;
        if (fabsf(target_mix - mix) < 1e-4f) mix = target_mix;
        gain += (target_gain - gain) * alpha;
        if (fabsf(target_gain - gain) < 1e-4f) gain = target_gain;

        dst_l[i] = (dl + (wl - dl) * mix) * gain;
        dst_r[i] = (dr + (wr - dr) * mix) * gain;

        if (++inst->fill == DAP_BLOCK_FRAMES) {
            process_one_block(inst);
            inst->fill = 0;
        }
    }
    inst->mix = mix;
    inst->gain_lin = gain;
}

static void swdap_cleanup(LADSPA_Handle h) {
    SwdapInst *inst = (SwdapInst *)h;
    if (!inst) return;
    if (inst->state && g_elf.api.shutdown) g_elf.api.shutdown(inst->state);
    free(inst->scratch);
    free(inst->mem);
    free(inst);
}

/* ---------- LADSPA Descriptor Table ---------- */

static const LADSPA_PortDescriptor g_port_descs[PORT_COUNT] = {
    LADSPA_PORT_INPUT  | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT  | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Enabled */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Endpoint */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Profile */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* IEQ Mode */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Virtual Bass */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Dialog Amount */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Surround Boost */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Volume Leveler */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Volume Max */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, /* Output Gain (dB) */
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_INPUT  | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_CONTROL, /* latency */
};

static const char *const g_port_names[PORT_COUNT] = {
    "Input L", "Input R", "Output L", "Output R",
    "Enabled", "Endpoint", "Profile", "IEQ Mode", "Virtual Bass",
    "Dialog Amount", "Surround Boost", "Volume Leveler", "Volume Max",
    "Output Gain (dB)",
    "GEQ 01", "GEQ 02", "GEQ 03", "GEQ 04", "GEQ 05",
    "GEQ 06", "GEQ 07", "GEQ 08", "GEQ 09", "GEQ 10",
    "GEQ 11", "GEQ 12", "GEQ 13", "GEQ 14", "GEQ 15",
    "GEQ 16", "GEQ 17", "GEQ 18", "GEQ 19", "GEQ 20",
    "latency",
};

#define GEQ_HINT { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_0, -160.0f, 160.0f }

static const LADSPA_PortRangeHint g_port_hints[PORT_COUNT] = {
    { 0, 0.0f, 0.0f }, { 0, 0.0f, 0.0f }, { 0, 0.0f, 0.0f }, { 0, 0.0f, 0.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_1, 0.0f, 1.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_0, 0.0f, 2.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_0, 0.0f, 5.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_MINIMUM, -1.0f, 3.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_MINIMUM, -1.0f, 100.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_MINIMUM, -1.0f, 16.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_MINIMUM, -1.0f, 256.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_MINIMUM, -1.0f, 10.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_INTEGER | LADSPA_HINT_DEFAULT_1, 0.0f, 1.0f },
    { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE | LADSPA_HINT_DEFAULT_0, -24.0f, 6.0f },
    GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT,
    GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT,
    GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT,
    GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT, GEQ_HINT,
    { 0, 0.0f, 0.0f },
};

static const LADSPA_Descriptor g_descriptor = {
    .UniqueID = 52010,
    .Label = "lapis_swdap",
    .Properties = LADSPA_PROPERTY_HARD_RT_CAPABLE,
    .Name = "Lenovo TB520FU Stock Dolby DAP",
    .Maker = "Lenovo-Yoga-Tab-Plus Linux",
    .Copyright = "GPL-2.0-only",
    .PortCount = PORT_COUNT,
    .PortDescriptors = g_port_descs,
    .PortNames = g_port_names,
    .PortRangeHints = g_port_hints,
    .ImplementationData = NULL,
    .instantiate = swdap_instantiate,
    .connect_port = swdap_connect_port,
    .activate = swdap_activate,
    .run = swdap_run,
    .run_adding = NULL,
    .set_run_adding_gain = NULL,
    .deactivate = NULL,
    .cleanup = swdap_cleanup,
};

__attribute__((visibility("default")))
const LADSPA_Descriptor *ladspa_descriptor(unsigned long index) {
    return index == 0 ? &g_descriptor : NULL;
}
