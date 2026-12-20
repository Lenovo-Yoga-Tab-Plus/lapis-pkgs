import GLib from 'gi://GLib';
import Gio from 'gi://Gio';

const SAMPLE_RATE = 48000;
const CHANNELS = 2;
const LEAD_PAD_MS = 4;
const TAIL_PAD_MS = 20;
const CACHE_TAG = 'v2';

export const SOUND_STYLES = ['soft', 'click', 'tick', 'pop', 'mechanical'];
export const SOUND_LABELS = ['Soft', 'Click', 'Tick', 'Pop', 'Mechanical'];
export const KEY_TONES = ['default', 'space', 'backspace', 'enter'];

const TONE_MODIFIERS = {
    default: {pitch: 1.0, gain: 1.0, duration: 1.0},
    space: {pitch: 0.76, gain: 1.05, duration: 1.18},
    backspace: {pitch: 0.86, gain: 0.85, duration: 0.95},
    enter: {pitch: 0.70, gain: 1.15, duration: 1.22},
};

function makeRng(seed) {
    let state = seed >>> 0;
    return () => {
        state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
        return (state / 0x80000000) - 1;
    };
}

function renderSamples(style, tone) {
    const mod = TONE_MODIFIERS[tone] ?? TONE_MODIFIERS.default;
    const rng = makeRng(0x1a915 + SOUND_STYLES.indexOf(style) * 97);
    const ms = {
        soft: 22,
        click: 18,
        tick: 10,
        pop: 28,
        mechanical: 34,
    }[style] ?? 22;

    const count = Math.max(240, Math.round(SAMPLE_RATE * (ms * mod.duration) / 1000));
    const samples = new Float32Array(count);
    let phase = 0;
    let phase2 = 0;
    let lp1 = 0;
    let lp2 = 0;

    for (let i = 0; i < count; i++) {
        const t = i / SAMPLE_RATE;
        const u = i / count;
        const noise = rng();
        // 2-pole low-pass keeps transient noise smooth on tablet speakers.
        lp1 = lp1 * 0.78 + noise * 0.22;
        lp2 = lp2 * 0.72 + lp1 * 0.28;
        let sample = 0;

        if (style === 'click') {
            const freq = (1100 - 680 * Math.pow(u, 0.45)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0044 * mod.duration));
            const snap = Math.exp(-t / 0.0014) * lp2 * 0.45;
            sample = Math.sin(phase) * env * 0.88 + snap;
        } else if (style === 'tick') {
            const freq = (1950 - 1100 * Math.pow(u, 0.4)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0020 * mod.duration));
            const snap = Math.exp(-t / 0.0008) * lp2 * 0.28;
            sample = Math.sin(phase) * env * 0.92 + snap;
        } else if (style === 'pop') {
            const freq = (u < 0.32
                ? 420 + 360 * (u / 0.32)
                : 780 - 520 * ((u - 0.32) / 0.68)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0075 * mod.duration));
            sample = Math.sin(phase) * env;
        } else if (style === 'mechanical') {
            const fBody = (230 - 90 * u) * mod.pitch;
            const fSnap = (1450 - 700 * u) * mod.pitch;
            phase += 2 * Math.PI * fBody / SAMPLE_RATE;
            phase2 += 2 * Math.PI * fSnap / SAMPLE_RATE;
            const snapEnv = Math.exp(-t / 0.0022);
            const bodyT = Math.max(0, t - 0.0038);
            const bodyEnv = t >= 0.0038 ? Math.exp(-bodyT / (0.0078 * mod.duration)) : 0;
            const clack = Math.exp(-t / 0.0020) * lp2 * 0.48;
            sample = Math.sin(phase2) * snapEnv * 0.45 +
                clack +
                Math.sin(phase) * bodyEnv * 0.95;
        } else {
            // 'soft': warm subtle tap
            const freq = (340 - 190 * Math.pow(u, 0.55)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0058 * mod.duration));
            const tap = Math.exp(-t / 0.0018) * lp2 * 0.20;
            sample = Math.sin(phase) * env * 0.92 + tap;
        }

        samples[i] = sample;
    }

    // Smooth fade-in and fade-out eliminate step discontinuities / crackle.
    const fadeIn = Math.min(count, Math.round(SAMPLE_RATE * 0.0012));
    for (let i = 0; i < fadeIn; i++) {
        const w = 0.5 * (1 - Math.cos(Math.PI * i / fadeIn));
        samples[i] *= w;
    }
    const fadeOut = Math.min(count, Math.round(SAMPLE_RATE * 0.0025));
    for (let i = 0; i < fadeOut; i++) {
        const w = 0.5 * (1 - Math.cos(Math.PI * i / fadeOut));
        samples[count - 1 - i] *= w;
    }

    // Remove DC offset and normalize peak with headroom.
    let mean = 0;
    for (let i = 0; i < count; i++)
        mean += samples[i];
    mean /= count;

    let peak = 0;
    for (let i = 0; i < count; i++) {
        samples[i] -= mean;
        const abs = Math.abs(samples[i]);
        if (abs > peak)
            peak = abs;
    }

    const scale = peak > 0 ? (0.80 * mod.gain) / peak : 0;
    for (let i = 0; i < count; i++)
        samples[i] *= scale;

    return samples;
}

export function buildWavBytes(style, volumePercent, tone = 'default') {
    const safeStyle = SOUND_STYLES.includes(style) ? style : 'soft';
    const clampedVol = Math.max(0, Math.min(100, Math.round(volumePercent)));
    const gain = Math.pow(clampedVol / 100, 1.6);
    const body = renderSamples(safeStyle, tone);
    const leadFrames = Math.round(SAMPLE_RATE * LEAD_PAD_MS / 1000);
    const tailFrames = Math.round(SAMPLE_RATE * TAIL_PAD_MS / 1000);
    const totalFrames = leadFrames + body.length + tailFrames;
    const frameBytes = CHANNELS * 2;
    const dataSize = totalFrames * frameBytes;
    const buffer = new ArrayBuffer(44 + dataSize);
    const view = new DataView(buffer);

    const writeStr = (offset, str) => {
        for (let i = 0; i < str.length; i++)
            view.setUint8(offset + i, str.charCodeAt(i));
    };

    writeStr(0, 'RIFF');
    view.setUint32(4, 36 + dataSize, true);
    writeStr(8, 'WAVE');
    writeStr(12, 'fmt ');
    view.setUint32(16, 16, true);                 // PCM chunk size
    view.setUint16(20, 1, true);                  // PCM format
    view.setUint16(22, CHANNELS, true);           // Stereo matches speaker sink
    view.setUint32(24, SAMPLE_RATE, true);        // Sample rate
    view.setUint32(28, SAMPLE_RATE * frameBytes, true);
    view.setUint16(32, frameBytes, true);         // Block align
    view.setUint16(34, 16, true);                 // Bits per sample
    writeStr(36, 'data');
    view.setUint32(40, dataSize, true);

    for (let i = 0; i < body.length; i++) {
        const s = Math.max(-1, Math.min(1, body[i] * gain));
        const pcm = Math.round(s * 32767);
        const off = 44 + (leadFrames + i) * frameBytes;
        view.setInt16(off, pcm, true);
        view.setInt16(off + 2, pcm, true);
    }

    return new Uint8Array(buffer);
}

export function getSoundCacheDir() {
    const dirPath = GLib.build_filenamev([GLib.get_user_cache_dir(), 'lapis-osk']);
    GLib.mkdir_with_parents(dirPath, 0o700);
    return dirPath;
}

export function writeSoundPack(style, volumePercent) {
    const safeStyle = SOUND_STYLES.includes(style) ? style : 'soft';
    const clampedVol = Math.max(0, Math.min(100, Math.round(volumePercent)));
    const cacheDir = getSoundCacheDir();
    const files = {};
    for (const tone of KEY_TONES) {
        const bytes = buildWavBytes(safeStyle, clampedVol, tone);
        const path = GLib.build_filenamev(
            [cacheDir, `${CACHE_TAG}-${safeStyle}-${clampedVol}-${tone}.wav`]);
        if (!GLib.file_test(path, GLib.FileTest.EXISTS))
            GLib.file_set_contents(path, bytes);
        files[tone] = Gio.File.new_for_path(path);
    }
    return files;
}

export function pruneOldSoundFiles(keepStyle, keepVolume) {
    try {
        const safeStyle = SOUND_STYLES.includes(keepStyle) ? keepStyle : 'soft';
        const cacheDir = getSoundCacheDir();
        const prefix = `${CACHE_TAG}-${safeStyle}-${Math.max(0, Math.min(100, Math.round(keepVolume)))}-`;
        const dir = Gio.File.new_for_path(cacheDir);
        const iter = dir.enumerate_children(
            'standard::name', Gio.FileQueryInfoFlags.NONE, null);
        let info;
        while ((info = iter.next_file(null)) !== null) {
            const name = info.get_name();
            if (name.endsWith('.wav') && !name.startsWith(prefix)) {
                try {
                    dir.get_child(name).delete(null);
                } catch {
                    // Best-effort cache cleanup.
                }
            }
        }
        iter.close(null);
    } catch {
        // Ignore cache cleanup errors.
    }
}
