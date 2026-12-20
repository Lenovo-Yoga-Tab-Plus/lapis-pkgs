import GLib from 'gi://GLib';
import Gio from 'gi://Gio';

const SAMPLE_RATE = 48000;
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
    let lp = 0;

    for (let i = 0; i < count; i++) {
        const t = i / SAMPLE_RATE;
        const u = i / count;
        const noise = rng();
        lp = lp * 0.65 + noise * 0.35;
        let sample = 0;

        if (style === 'click') {
            const freq = (1150 - 730 * Math.pow(u, 0.45)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0042 * mod.duration));
            const snap = Math.exp(-t / 0.0011) * lp * 0.65;
            sample = Math.sin(phase) * env * 0.85 + snap;
        } else if (style === 'tick') {
            const freq = (2100 - 1200 * Math.pow(u, 0.4)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const env = Math.exp(-t / (0.0019 * mod.duration));
            const snap = Math.exp(-t / 0.00055) * noise * 0.4;
            sample = Math.sin(phase) * env * 0.9 + snap;
        } else if (style === 'pop') {
            const freq = (u < 0.32
                ? 420 + 360 * (u / 0.32)
                : 780 - 520 * ((u - 0.32) / 0.68)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const attack = Math.min(1, t / 0.0018);
            const env = attack * Math.exp(-t / (0.0075 * mod.duration));
            sample = Math.sin(phase) * env;
        } else if (style === 'mechanical') {
            const fBody = (230 - 90 * u) * mod.pitch;
            const fSnap = (1650 - 800 * u) * mod.pitch;
            phase += 2 * Math.PI * fBody / SAMPLE_RATE;
            phase2 += 2 * Math.PI * fSnap / SAMPLE_RATE;
            const snapEnv = Math.exp(-t / 0.0018);
            const bodyT = Math.max(0, t - 0.0035);
            const bodyEnv = t >= 0.0035 ? Math.exp(-bodyT / (0.0075 * mod.duration)) : 0;
            const clack = Math.exp(-t / 0.0014) * lp * 0.7;
            sample = Math.sin(phase2) * snapEnv * 0.5 +
                clack +
                Math.sin(phase) * bodyEnv * 0.95;
        } else {
            // 'soft': warm subtle tap
            const freq = (340 - 190 * Math.pow(u, 0.55)) * mod.pitch;
            phase += 2 * Math.PI * freq / SAMPLE_RATE;
            const attack = Math.min(1, t / 0.0012);
            const env = attack * Math.exp(-t / (0.0058 * mod.duration));
            const tap = Math.exp(-t / 0.0016) * lp * 0.25;
            sample = Math.sin(phase) * env * 0.9 + tap;
        }

        samples[i] = sample;
    }

    // Smooth fade-out tail to eliminate end clicks.
    const fadeSamples = Math.min(count, Math.round(SAMPLE_RATE * 0.002));
    for (let i = 0; i < fadeSamples; i++) {
        const w = 0.5 * (1 - Math.cos(Math.PI * i / fadeSamples));
        samples[count - 1 - i] *= w;
    }

    // Remove DC offset and normalize peak.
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

    const scale = peak > 0 ? (0.85 * mod.gain) / peak : 0;
    for (let i = 0; i < count; i++)
        samples[i] *= scale;

    return samples;
}

export function buildWavBytes(style, volumePercent, tone = 'default') {
    const safeStyle = SOUND_STYLES.includes(style) ? style : 'soft';
    const clampedVol = Math.max(0, Math.min(100, Math.round(volumePercent)));
    const gain = Math.pow(clampedVol / 100, 1.6);
    const samples = renderSamples(safeStyle, tone);
    const dataSize = samples.length * 2;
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
    view.setUint32(16, 16, true);           // PCM chunk size
    view.setUint16(20, 1, true);            // PCM format
    view.setUint16(22, 1, true);            // Mono
    view.setUint32(24, SAMPLE_RATE, true);  // Sample rate
    view.setUint32(28, SAMPLE_RATE * 2, true); // Byte rate
    view.setUint16(32, 2, true);            // Block align
    view.setUint16(34, 16, true);           // Bits per sample
    writeStr(36, 'data');
    view.setUint32(40, dataSize, true);

    for (let i = 0; i < samples.length; i++) {
        const s = Math.max(-1, Math.min(1, samples[i] * gain));
        view.setInt16(44 + i * 2, Math.round(s * 32767), true);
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
        const path = GLib.build_filenamev([cacheDir, `${safeStyle}-${clampedVol}-${tone}.wav`]);
        if (!GLib.file_test(path, GLib.FileTest.EXISTS))
            GLib.file_set_contents(path, bytes);
        files[tone] = Gio.File.new_for_path(path);
    }
    return files;
}

export function pruneOldSoundFiles(keepStyle, keepVolume) {
    try {
        const cacheDir = getSoundCacheDir();
        const prefix = `${keepStyle}-${Math.max(0, Math.min(100, Math.round(keepVolume)))}-`;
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
