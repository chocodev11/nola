#include "record_media.h"

#include <QDir>
#include <QLibrary>

#include <algorithm>
#include <cstring>

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#include <strmif.h>
#include <wrl/client.h>

namespace Zalos::Core::Platform::Record {

namespace {

using Microsoft::WRL::ComPtr;

constexpr GUID kMoovFirst{0xf672e3ac, 0xe1e6, 0x4f10, {0xb5, 0xec, 0x5f, 0x3b, 0x30, 0x82, 0x88, 0x16}};
constexpr DWORD kVideoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD kAudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

struct Api {
    decltype(&::MFStartup) startup;
    decltype(&::MFCreateAttributes) attributes;
    decltype(&::MFCreateMediaType) mediaType;
    decltype(&::MFCreateSample) sample;
    decltype(&::MFCreateMemoryBuffer) buffer;
    decltype(&::MFCreateSinkWriterFromURL) sinkWriter;
    decltype(&::MFCreateSourceReaderFromURL) sourceReader;
};

template <typename T>
void resolve(T& target, const char* library, const char* name) {
    target = reinterpret_cast<T>(QLibrary::resolve(QString::fromLatin1(library), name));
}

const Api* media() {
    static const std::optional<Api> loaded = []() -> std::optional<Api> {
        Api api{};
        resolve(api.startup, "mfplat", "MFStartup");
        resolve(api.attributes, "mfplat", "MFCreateAttributes");
        resolve(api.mediaType, "mfplat", "MFCreateMediaType");
        resolve(api.sample, "mfplat", "MFCreateSample");
        resolve(api.buffer, "mfplat", "MFCreateMemoryBuffer");
        resolve(api.sinkWriter, "mfreadwrite", "MFCreateSinkWriterFromURL");
        resolve(api.sourceReader, "mfreadwrite", "MFCreateSourceReaderFromURL");
        if (!api.startup || !api.attributes || !api.mediaType || !api.sample || !api.buffer || !api.sinkWriter
            || !api.sourceReader) {
            return std::nullopt;
        }
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(api.startup(MF_VERSION, MFSTARTUP_LITE))) return std::nullopt;
        return api;
    }();
    return loaded ? &*loaded : nullptr;
}

const wchar_t* wide(const QString& text) {
    return reinterpret_cast<const wchar_t*>(text.utf16());
}

ComPtr<IMFMediaType> mediaType(const GUID& major, const GUID& subtype) {
    ComPtr<IMFMediaType> type;
    media()->mediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, major);
    type->SetGUID(MF_MT_SUBTYPE, subtype);
    return type;
}

ComPtr<IMFMediaType> videoType(const GUID& subtype, QSize size, int fps) {
    ComPtr<IMFMediaType> type = mediaType(MFMediaType_Video, subtype);
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(size.width()), static_cast<UINT32>(size.height()));
    MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
    MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return type;
}

ComPtr<IMFMediaType> soundType(const GUID& subtype, UINT32 bytesPerSecond) {
    ComPtr<IMFMediaType> type = mediaType(MFMediaType_Audio, subtype);
    type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kSampleRate);
    type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
    type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
    return type;
}

ComPtr<IMFMediaType> pcmType() {
    ComPtr<IMFMediaType> type = soundType(MFAudioFormat_PCM, kSampleRate * 2);
    type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
    return type;
}

ComPtr<IMFSample> makeSample(const void* data, qsizetype size, qint64 at, qint64 duration) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* target = nullptr;
    if (FAILED(media()->buffer(static_cast<DWORD>(size), &buffer)) || FAILED(media()->sample(&sample))
        || FAILED(buffer->Lock(&target, nullptr, nullptr))) {
        return {};
    }
    std::memcpy(target, data, static_cast<size_t>(size));
    buffer->Unlock();
    buffer->SetCurrentLength(static_cast<DWORD>(size));
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(at);
    sample->SetSampleDuration(duration);
    return sample;
}

ComPtr<IMFSourceReader> openReader(const QString& path, IMFAttributes* options) {
    ComPtr<IMFSourceReader> reader;
    if (!media() || FAILED(media()->sourceReader(wide(QDir::toNativeSeparators(path)), options, &reader))) return {};
    return reader;
}

struct Layout {
    int rows{0};
    LONG stride{0};
};

Layout layoutOf(IMFSourceReader* reader) {
    ComPtr<IMFMediaType> type;
    UINT32 width = 0;
    UINT32 height = 0;
    if (FAILED(reader->GetCurrentMediaType(kVideoStream, &type))) return {};
    MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
    return {static_cast<int>(height), static_cast<LONG>(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width * 4))};
}

QImage frameOf(IMFSample* sample, const Layout& layout, QSize size) {
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return {};
    QImage image(size, QImage::Format_RGB32);
    const auto copy = [&image, size](const BYTE* top, LONG pitch) {
        for (int y = 0; y < size.height(); ++y) {
            std::memcpy(image.scanLine(y), top + static_cast<qptrdiff>(y) * pitch, static_cast<size_t>(size.width()) * 4);
        }
    };
    ComPtr<IMF2DBuffer> flat;
    BYTE* data = nullptr;
    LONG pitch = 0;
    if (SUCCEEDED(buffer.As(&flat)) && SUCCEEDED(flat->Lock2D(&data, &pitch))) {
        copy(data, pitch);
        flat->Unlock2D();
        return image;
    }
    if (FAILED(buffer->Lock(&data, nullptr, nullptr))) return {};
    pitch = layout.stride;
    copy(pitch < 0 ? data - static_cast<qptrdiff>(layout.rows - 1) * pitch : data, pitch);
    buffer->Unlock();
    return image;
}

QByteArray soundOf(IMFSample* sample) {
    ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    DWORD length = 0;
    if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &length))) return {};
    const QByteArray pcm(reinterpret_cast<const char*>(data), static_cast<qsizetype>(length));
    buffer->Unlock();
    return pcm;
}

}

struct Mp4Writer::State {
    ComPtr<IMFSinkWriter> writer;
    ComPtr<ICodecAPI> codec;
    DWORD videoStream{0};
    DWORD audioStream{0};
    int fps{kDefaultFps};
    QImage pending;
    qint64 pendingAt{0};
    qint64 keyAt{0};

    bool writePending(qint64 duration) {
        if (codec && pendingAt - keyAt >= 2 * kSecond) {
            VARIANT value{};
            value.vt = VT_UI4;
            value.ulVal = 1;
            codec->SetValue(&CODECAPI_AVEncVideoForceKeyFrame, &value);
            keyAt = pendingAt;
        }
        const ComPtr<IMFSample> sample = makeSample(pending.constBits(), pending.sizeInBytes(), pendingAt, duration);
        return sample && SUCCEEDED(writer->WriteSample(videoStream, sample.Get()));
    }
};

Mp4Writer::Mp4Writer() = default;
Mp4Writer::~Mp4Writer() = default;

bool Mp4Writer::open(const QString& path, QSize size, int fps, int bitrate, bool audio) {
    const Api* api = media();
    if (!api) return false;
    auto state = std::make_unique<State>();
    state->fps = fps;

    ComPtr<IMFAttributes> options;
    if (FAILED(api->attributes(&options, 2))) return false;
    options->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    options->SetUINT32(kMoovFirst, TRUE);
    if (FAILED(api->sinkWriter(wide(QDir::toNativeSeparators(path)), nullptr, options.Get(), &state->writer))) return false;

    const ComPtr<IMFMediaType> h264 = videoType(MFVideoFormat_H264, size, fps);
    h264->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate));
    h264->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
    const ComPtr<IMFMediaType> pixels = videoType(MFVideoFormat_RGB32, size, fps);
    pixels->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(size.width() * 4));
    ComPtr<IMFAttributes> encoding;
    if (FAILED(api->attributes(&encoding, 1))) return false;
    encoding->SetUINT32(CODECAPI_AVEncMPVGOPSize, static_cast<UINT32>(fps * 2));
    if (FAILED(state->writer->AddStream(h264.Get(), &state->videoStream))
        || FAILED(state->writer->SetInputMediaType(state->videoStream, pixels.Get(), encoding.Get()))) {
        return false;
    }

    if (audio) {
        const ComPtr<IMFMediaType> aac = soundType(MFAudioFormat_AAC, 12000);
        if (FAILED(state->writer->AddStream(aac.Get(), &state->audioStream))
            || FAILED(state->writer->SetInputMediaType(state->audioStream, pcmType().Get(), nullptr))) {
            return false;
        }
    }

    if (FAILED(state->writer->BeginWriting())) return false;
    state->writer->GetServiceForStream(state->videoStream, GUID_NULL, IID_ICodecAPI,
                                       reinterpret_cast<void**>(state->codec.ReleaseAndGetAddressOf()));
    m_state = std::move(state);
    return true;
}

bool Mp4Writer::video(qint64 at, const QImage& frame) {
    State& s = *m_state;
    if (s.pending.isNull()) {
        s.pendingAt = at;
    } else if (at > s.pendingAt) {
        if (!s.writePending(at - s.pendingAt)) return false;
        s.pendingAt = at;
    }
    s.pending = frame.convertToFormat(QImage::Format_RGB32);
    return true;
}

bool Mp4Writer::audio(qint64 at, const QByteArray& pcm) {
    const qint64 duration = pcm.size() / 2 * kSecond / kSampleRate;
    const ComPtr<IMFSample> sample = makeSample(pcm.constData(), pcm.size(), at, duration);
    return sample && SUCCEEDED(m_state->writer->WriteSample(m_state->audioStream, sample.Get()));
}

bool Mp4Writer::finish(qint64 end) {
    if (!m_state || m_state->pending.isNull()) return false;
    State& s = *m_state;
    const bool written = s.writePending(std::max(end - s.pendingAt, kSecond / s.fps));
    const bool finalized = SUCCEEDED(s.writer->Finalize());
    m_state.reset();
    return written && finalized;
}

std::optional<Movie> probe(const QString& path) {
    const ComPtr<IMFSourceReader> reader = openReader(path, nullptr);
    if (!reader) return std::nullopt;
    Movie movie;
    ComPtr<IMFMediaType> type;
    for (DWORD stream = 0; SUCCEEDED(reader->GetNativeMediaType(stream, 0, type.ReleaseAndGetAddressOf())); ++stream) {
        GUID major{};
        GUID subtype{};
        type->GetGUID(MF_MT_MAJOR_TYPE, &major);
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        if (major == MFMediaType_Video) {
            UINT32 width = 0;
            UINT32 height = 0;
            MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
            movie.size = QSize(static_cast<int>(width), static_cast<int>(height));
            movie.h264 = subtype == MFVideoFormat_H264;
        } else if (major == MFMediaType_Audio) {
            movie.audio = true;
            movie.aac = subtype == MFAudioFormat_AAC;
        }
    }
    PROPVARIANT value{};
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value))) {
        movie.duration = static_cast<qint64>(value.uhVal.QuadPart);
    }
    return movie;
}

bool trim(const QString& input, const QString& output, qint64 from, qint64 to) {
    const std::optional<Movie> movie = probe(input);
    if (!movie || movie->size.isEmpty()) return false;
    to = std::min(to, movie->duration);
    if (from < 0 || to <= from) return false;

    ComPtr<IMFAttributes> options;
    if (FAILED(media()->attributes(&options, 1))) return false;
    options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    const ComPtr<IMFSourceReader> reader = openReader(input, options.Get());
    if (!reader
        || FAILED(reader->SetCurrentMediaType(kVideoStream, nullptr, mediaType(MFMediaType_Video, MFVideoFormat_RGB32).Get()))
        || (movie->audio && FAILED(reader->SetCurrentMediaType(kAudioStream, nullptr, pcmType().Get())))) {
        return false;
    }
    PROPVARIANT position{};
    position.vt = VT_I8;
    position.hVal.QuadPart = from;
    if (FAILED(reader->SetCurrentPosition(GUID_NULL, position))) return false;

    Mp4Writer writer;
    if (!writer.open(output, movie->size, kDefaultFps, kDefaultBitrate, movie->audio)) return false;
    Layout layout = layoutOf(reader.Get());
    bool videoDone = false;
    bool soundDone = !movie->audio;
    LONGLONG videoAt = 0;
    LONGLONG soundAt = 0;
    while (!videoDone || !soundDone) {
        const bool takeVideo = !videoDone && (soundDone || videoAt <= soundAt);
        DWORD flags = 0;
        LONGLONG at = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(takeVideo ? kVideoStream : kAudioStream, 0, nullptr, &flags, &at, &sample))) return false;
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && takeVideo) layout = layoutOf(reader.Get());
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) || (sample && at >= to)) {
            (takeVideo ? videoDone : soundDone) = true;
            continue;
        }
        if (!sample) continue;
        (takeVideo ? videoAt : soundAt) = at;
        if (takeVideo) {
            const QImage frame = frameOf(sample.Get(), layout, movie->size);
            if (frame.isNull() || !writer.video(std::max<qint64>(0, at - from), frame)) return false;
            continue;
        }
        const QByteArray pcm = soundOf(sample.Get());
        const qint64 samples = pcm.size() / 2;
        const qint64 first = std::clamp<qint64>((from - at) * kSampleRate / kSecond, 0, samples);
        const qint64 last = std::clamp<qint64>((to - at) * kSampleRate / kSecond, 0, samples);
        if (last <= first) continue;
        if (!writer.audio(std::max<qint64>(0, at - from), pcm.mid(first * 2, (last - first) * 2))) return false;
    }
    return writer.finish(to - from);
}

}
