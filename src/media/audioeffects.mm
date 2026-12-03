#include "audioeffects.h"
#include <QJsonArray>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <type_traits>
#include <vector>

namespace {
enum class Timbre { Original, Deep, Chipmunk, Robot };
enum Effect { Echo = 1, Room = 2, Phone = 4, Tremolo = 8, Underwater = 16 };

constexpr std::array timbreIds{"original", "deep", "chipmunk", "robot"};
constexpr std::array effectIds{"echo", "room", "phone", "tremolo", "underwater"};

template<size_t N> int indexOf(const std::array<const char *, N> &ids, const QString &value) {
    const auto it = std::find(ids.begin(), ids.end(), value);
    return it == ids.end() ? -1 : int(it - ids.begin());
}

struct Delay {
    std::vector<float> samples;
    size_t head = 0;
    void prepare(int frames) { samples.assign(std::max(1, frames), 0.f); }
    void reset() {
        std::fill(samples.begin(), samples.end(), 0.f);
        head = 0;
    }
    void push(float sample) {
        samples[head] = sample;
        if (++head == samples.size()) head = 0;
    }
    float feedback(float input, float gain) {
        const auto delayed = samples[head];
        push(input + gain * delayed);
        return delayed;
    }
    float atDelay(double frames) const {
        const size_t lag = size_t(frames);
        const size_t i = head >= lag ? head - lag : samples.size() - lag + head;
        const size_t j = i ? i - 1 : samples.size() - 1;
        return samples[i] + float(frames - lag) * (samples[j] - samples[i]);
    }
};

struct Settings {
    Timbre timbre = Timbre::Original;
    int effects = 0;
    float gain = 1;
};

struct Channel {
    Delay pitch, echo;
    std::array<Delay, 4> room;
    double pitchPhase = 0, robotPhase = 0, tremoloPhase = 0;
    float phoneBass = 0, phoneTreble = 0, water = 0, water2 = 0;
    int pitchWarmup = 0;

    void reset() {
        pitch.reset();
        echo.reset();
        for (auto &d : room) d.reset();
        pitchPhase = robotPhase = tremoloPhase = 0;
        phoneBass = phoneTreble = water = water2 = 0;
        pitchWarmup = 0;
    }
};

struct Tap {
    explicit Tap(Settings s) : settings(s) {}
    Settings settings;
    AudioStreamBasicDescription format{};
    std::vector<Channel> channels;
    double window = 0, pitchStep = 0, robotStep = 0, tremoloStep = 0;
    float bassAlpha = 0, trebleAlpha = 0, waterAlpha = 0;
    std::array<float, 2048> wave;

    void prepare(const AudioStreamBasicDescription &f) {
        format = f;
        const double rate = format.mSampleRate;
        channels.clear();
        if (!(rate > 0)) return;
        channels.resize(format.mChannelsPerFrame);
        const auto pole = [rate](double hz) { return float(-std::expm1(-2 * std::numbers::pi * hz / rate)); };
        bassAlpha = pole(420);
        trebleAlpha = pole(2550);
        waterAlpha = pole(550);
        window = std::max(8., std::round(rate * .040));
        const bool pitched = settings.timbre == Timbre::Deep || settings.timbre == Timbre::Chipmunk;
        const double ratio = std::exp2((settings.timbre == Timbre::Deep ? -4. : 6.) / 12.);
        pitchStep = (1 - ratio) / window;
        robotStep = 42. / rate;
        tremoloStep = 5.5 / rate;
        for (size_t i = 0; i < wave.size(); ++i)
            wave[i] = std::cos(2 * std::numbers::pi * i / wave.size());
        constexpr std::array roomTimes{.0297, .0371, .0411, .0437};
        for (auto &ch : channels) {
            if (pitched) ch.pitch.prepare(int(window) + 4);
            if (settings.effects & Echo) ch.echo.prepare(std::lround(rate * .215));
            if (settings.effects & Room)
                for (size_t i = 0; i < roomTimes.size(); ++i) ch.room[i].prepare(std::lround(rate * roomTimes[i]));
        }
    }

    static double wrap(double phase) {
        if (phase < 0) return phase + 1;
        return phase >= 1 ? phase - 1 : phase;
    }
    float cosine(double phase) const { return wave[size_t(phase * wave.size()) % wave.size()]; }

    float sample(Channel &ch, float x) const {
        if (!ch.pitch.samples.empty()) {
            // Two overlapping grains travel through the delay at the desired pitch ratio.
            // Their complementary Hann windows keep output duration and channel alignment intact.
            const double a = ch.pitchPhase, b = wrap(a + .5);
            const float weight = .5f - .5f * cosine(a);
            const float shifted = weight * ch.pitch.atDelay(1 + window * a)
                                + (1 - weight) * ch.pitch.atDelay(1 + window * b);
            ch.pitch.push(x);
            ch.pitchPhase = wrap(a + pitchStep);
            // Retain the source attack as the history fills after startup or a seek.
            if (ch.pitchWarmup < int(window)) {
                const float fade = ++ch.pitchWarmup / float(window);
                x += fade * (shifted - x);
            } else x = shifted;
        } else if (settings.timbre == Timbre::Robot) {
            x *= .20f + .80f * cosine(ch.robotPhase);
            ch.robotPhase = wrap(ch.robotPhase + robotStep);
        }
        if (settings.effects & Phone) {
            ch.phoneBass += bassAlpha * (x - ch.phoneBass);
            ch.phoneTreble += trebleAlpha * (x - ch.phoneBass - ch.phoneTreble);
            const float driven = 2.4f * ch.phoneTreble;
            x = driven / (1 + std::abs(driven));
        }
        if (settings.effects & Underwater) {
            ch.water += waterAlpha * (x - ch.water);
            ch.water2 += waterAlpha * (ch.water - ch.water2);
            x = ch.water2;
        }
        if (settings.effects & Tremolo) {
            x *= .64f + .36f * cosine(ch.tremoloPhase);
            ch.tremoloPhase = wrap(ch.tremoloPhase + tremoloStep);
        }
        if (settings.effects & Room) {
            float reflections = 0;
            for (auto &d : ch.room) reflections += d.feedback(x, .63f);
            x = .76f * x + .08f * reflections;
        }
        if (settings.effects & Echo) x = .80f * x + .38f * ch.echo.feedback(x, .34f);
        return x * settings.gain;
    }

    template<typename T> void process(AudioBuffer &buf, size_t firstChannel, size_t frames) {
        const size_t stride = buf.mNumberChannels;
        if (!stride || !buf.mData || firstChannel + stride > channels.size()) return;
        frames = std::min(frames, size_t(buf.mDataByteSize) / sizeof(T) / stride);
        auto *data = static_cast<T *>(buf.mData);
        double scale = 1;
        if constexpr (std::is_integral_v<T>) {
            const unsigned fraction = (format.mFormatFlags & kLinearPCMFormatFlagsSampleFractionMask)
                                    >> kLinearPCMFormatFlagsSampleFractionShift;
            scale = std::ldexp(1., fraction ? int(fraction) : std::numeric_limits<T>::digits);
        }
        for (size_t j = 0; j < stride; ++j) {
            auto &ch = channels[firstChannel + j];
            for (size_t i = 0; i < frames; ++i) {
                auto &value = data[i * stride + j];
                const float out = sample(ch, float(value / scale));
                if constexpr (std::is_integral_v<T>)
                    value = T(std::clamp(out * scale, double(std::numeric_limits<T>::lowest()), double(std::numeric_limits<T>::max())));
                else value = out;
            }
        }
    }
};
Tap &state(MTAudioProcessingTapRef tap) { return *static_cast<Tap *>(MTAudioProcessingTapGetStorage(tap)); }
}

bool AudioEffects::validTimbre(const QString &id) { return indexOf(timbreIds, id) >= 0; }
bool AudioEffects::validEffect(const QString &id) { return indexOf(effectIds, id) >= 0; }

MTAudioProcessingTapRef AudioEffects::createTap(const QJsonObject &clip, float multiplier) {
    Settings settings;
    settings.gain = multiplier;
    const int timbre = indexOf(timbreIds, clip["audioTimbre"].toString());
    if (timbre >= 0) settings.timbre = Timbre(timbre);
    for (const auto &effect : clip["audioEffects"].toArray()) {
        const int index = indexOf(effectIds, effect.toString());
        if (index >= 0) settings.effects |= 1 << index;
    }
    MTAudioProcessingTapCallbacks cb{};
    cb.version = kMTAudioProcessingTapCallbacksVersion_0;
    cb.clientInfo = &settings;
    cb.init = [](MTAudioProcessingTapRef, void *info, void **storage) { *storage = new Tap(*static_cast<Settings *>(info)); };
    cb.finalize = [](MTAudioProcessingTapRef tap) { delete &state(tap); };
    cb.prepare = [](MTAudioProcessingTapRef tap, CMItemCount, const AudioStreamBasicDescription *fmt) { state(tap).prepare(*fmt); };
    cb.process = [](MTAudioProcessingTapRef tap, CMItemCount frames, MTAudioProcessingTapFlags incoming,
                    AudioBufferList *buffers, CMItemCount *actual, MTAudioProcessingTapFlags *flags) {
        if (MTAudioProcessingTapGetSourceAudio(tap, frames, buffers, flags, nullptr, actual) != noErr) {
            *actual = 0;
            return;
        }
        auto &s = state(tap);
        if ((incoming | *flags) & kMTAudioProcessingTapFlag_StartOfStream)
            for (auto &ch : s.channels) ch.reset();
        const auto &f = s.format;
        size_t channel = 0;
        for (UInt32 i = 0; i < buffers->mNumberBuffers; ++i) {
            auto &b = buffers->mBuffers[i];
            if (f.mFormatFlags & kAudioFormatFlagIsFloat) {
                if (f.mBitsPerChannel == 32) s.process<float>(b, channel, *actual);
                else if (f.mBitsPerChannel == 64) s.process<double>(b, channel, *actual);
            } else if (f.mFormatFlags & kAudioFormatFlagIsSignedInteger) {
                if (f.mBitsPerChannel == 16) s.process<int16_t>(b, channel, *actual);
                else if (f.mBitsPerChannel == 32) s.process<int32_t>(b, channel, *actual);
            }
            channel += b.mNumberChannels;
        }
    };
    MTAudioProcessingTapRef tap = nullptr;
    if (MTAudioProcessingTapCreate(kCFAllocatorDefault, &cb, kMTAudioProcessingTapCreationFlag_PreEffects, &tap) != noErr)
        return nullptr;
    return tap;
}
