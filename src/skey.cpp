#include <iostream>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <filesystem>

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#include "minimp3_ex.h"

#include <onnxruntime_cxx_api.h>

namespace {
    const char* KEY_MAP[] = {
        "A Major", "Bb Major", "B Major", "C Major", "C# Major", "D Major",
        "D# Major", "E Major", "F Major", "F# Major", "G Major", "G# Major",
        "B minor", "C minor", "C# minor", "D minor", "D# minor", "E minor",
        "F minor", "F# minor", "G minor", "G# minor", "A minor", "Bb minor"
    };

    constexpr int SR = 22050;
    constexpr int SEGMENT_SEC = 15;
    constexpr int SEGMENT_SAMPLES = SR * SEGMENT_SEC;
}

// Mezcla samples intercalados a mono
std::vector<float> to_mono(const float* data, size_t total_samples, uint32_t channels) {
    size_t frames = total_samples / channels;
    std::vector<float> mono(frames);
    for (size_t i = 0; i < frames; ++i) {
        float sum = 0;
        for (uint32_t c = 0; c < channels; ++c) sum += data[i * channels + c];
        mono[i] = sum / channels;
    }
    return mono;
}

void normalize(std::vector<float>& samples) {
    float peak = 0.0f;
    for (float s : samples) peak = std::max(peak, std::abs(s));
    if (peak > 0.0f) for (float& s : samples) s /= peak;
}

struct Audio {
    std::vector<float> data;
    int sample_rate = 0;
};

Audio load_audio(const std::string& path) {
    Audio audio;
    std::string ext = std::filesystem::path(path).extension().string();
    for (char& c : ext) c = std::tolower(c);

    if (ext == ".wav") {
        drwav wav;
        if (!drwav_init_file(&wav, path.c_str(), nullptr)) return {};
        std::vector<float> samples(wav.totalPCMFrameCount * wav.channels);
        drwav_read_pcm_frames_f32(&wav, wav.totalPCMFrameCount, samples.data());
        audio.sample_rate = wav.sampleRate;
        audio.data = to_mono(samples.data(), samples.size(), wav.channels);
        drwav_uninit(&wav);
    }
    else if (ext == ".mp3") {
        mp3dec_t dec;
        mp3dec_file_info_t info;
        if (mp3dec_load(&dec, path.c_str(), &info, nullptr, nullptr) != 0) return {};
        // minimp3 devuelve int16: convertir a float [-1, 1]
        std::vector<float> samples(info.samples);
        for (size_t i = 0; i < info.samples; ++i) samples[i] = info.buffer[i] / 32768.0f;
        free(info.buffer);
        audio.sample_rate = info.hz;
        audio.data = to_mono(samples.data(), samples.size(), info.channels);
    }
    else if (ext == ".flac") {
        drflac* flac = drflac_open_file(path.c_str(), nullptr);
        if (!flac) return {};
        audio.sample_rate = flac->sampleRate;
        uint32_t channels = flac->channels;
        uint64_t total_frames = flac->totalPCMFrameCount;
        std::vector<float> samples(total_frames * channels);
        drflac_read_pcm_frames_f32(flac, total_frames, samples.data());
        drflac_close(flac);
        audio.data = to_mono(samples.data(), samples.size(), channels);
    }

    if (!audio.data.empty()) normalize(audio.data);
    return audio;
}

std::vector<float> resample(const std::vector<float>& input, int orig_sr, int target_sr) {
    if (orig_sr == target_sr) return input;
    double ratio = static_cast<double>(target_sr) / orig_sr;
    std::vector<float> output(static_cast<size_t>(input.size() * ratio));
    for (size_t i = 0; i < output.size(); ++i) {
        double src = i / ratio;
        size_t i0 = static_cast<size_t>(src);
        size_t i1 = std::min(i0 + 1, input.size() - 1);
        double f = src - i0;
        output[i] = static_cast<float>(input[i0] * (1.0 - f) + input[i1] * f);
    }
    return output;
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: skey <audio.wav|mp3|flac>" << std::endl;
        return 1;
    }

    Audio audio = load_audio(argv[1]);
    if (audio.data.empty()) {
        std::cerr << "Error: could not load " << argv[1] << std::endl;
        return 1;
    }

    if (audio.sample_rate != SR)
        audio.data = resample(audio.data, audio.sample_rate, SR);

    double duration = audio.data.size() / static_cast<double>(SR);
    std::cout << "Loaded: " << argv[1] << " (" << duration << "s, " << SR << " Hz)" << std::endl;

    auto exe_dir = std::filesystem::path(argv[0]).parent_path();
    if (exe_dir.empty()) exe_dir = ".";
    auto model_path = exe_dir / "model" / "skey.onnx";

    if (!std::filesystem::exists(model_path)) {
        std::cerr << "Error: model not found at " << model_path << std::endl;
        return 1;
    }

    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "skey");
    Ort::SessionOptions opts;
    opts.SetIntraOpNumThreads(4);
#ifdef _WIN32
    Ort::Session session(env, model_path.wstring().c_str(), opts);
#else
    Ort::Session session(env, model_path.string().c_str(), opts);
#endif

    if (audio.data.size() < SEGMENT_SAMPLES / 4) {
        std::cerr << "Error: audio too short" << std::endl;
        return 1;
    }

    size_t n_segments = std::max(size_t{1}, audio.data.size() / SEGMENT_SAMPLES);
    std::vector<float> avg_probs(24, 0.0f);
    auto mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const char* in_names[] = {"audio"};
    const char* out_names[] = {"key_logits"};

    for (size_t i = 0; i < n_segments; ++i) {
        size_t start = i * SEGMENT_SAMPLES;
        std::vector<float> segment(SEGMENT_SAMPLES, 0.0f);
        size_t avail = std::min(static_cast<size_t>(SEGMENT_SAMPLES), audio.data.size() - start);
        std::copy(audio.data.begin() + start, audio.data.begin() + start + avail, segment.begin());

        std::vector<int64_t> shape = {1, 1, SEGMENT_SAMPLES};
        Ort::Value input = Ort::Value::CreateTensor<float>(mem, segment.data(), segment.size(), shape.data(), shape.size());
        auto output = session.Run(Ort::RunOptions{nullptr}, in_names, &input, 1, out_names, 1);
        float* probs = output[0].GetTensorMutableData<float>();
        for (int j = 0; j < 24; ++j) avg_probs[j] += probs[j];
    }

    for (float& p : avg_probs) p /= n_segments;

    int best = std::distance(avg_probs.begin(), std::max_element(avg_probs.begin(), avg_probs.end()));

    std::cout << "\nKey: " << KEY_MAP[best] << std::endl;
    std::cout << "Confidence: " << (avg_probs[best] * 100.0f) << "%" << std::endl;

    std::vector<int> idx(24);
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return avg_probs[a] > avg_probs[b]; });

    std::cout << "\nTop 3:" << std::endl;
    for (int i = 0; i < 3; ++i)
        std::cout << "  " << KEY_MAP[idx[i]] << ": " << (avg_probs[idx[i]] * 100.0f) << "%" << std::endl;

    return 0;
}