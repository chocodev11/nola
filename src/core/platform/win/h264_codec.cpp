#include "call/h264_codec.h"

#include "record_media.h"

#include <QByteArrayView>
#include <QRect>

#include <array>
#include <cstring>

#include <codecapi.h>
#include <combaseapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <strmif.h>
#include <wmcodecdsp.h>

namespace Zalos::Core::Call {

namespace {

namespace Record = Platform::Record;
using Microsoft::WRL::ComPtr;

constexpr UINT32 kGopSize = 0x10000;
constexpr ULONG kScreenMinQp = 28;

ComPtr<IMFTransform> createTransform(const CLSID& id) {
    ComPtr<IMFTransform> transform;
    CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IMFTransform),
                     reinterpret_cast<void**>(transform.GetAddressOf()));
    return transform;
}

QString probeCodecs() {
    if (!Record::media()) return QStringLiteral("Media Foundation not found");
    CO_MTA_USAGE_COOKIE usage{};
    CoIncrementMTAUsage(&usage);
    if (!createTransform(__uuidof(CMSH264EncoderMFT))) return QStringLiteral("no H.264 encoder");
    if (!createTransform(__uuidof(CMSH264DecoderMFT))) return QStringLiteral("no H.264 decoder");
    return {};
}

bool setNumber(ICodecAPI* api, const GUID& key, ULONG number) {
    VARIANT value{};
    value.vt = VT_UI4;
    value.ulVal = number;
    return SUCCEEDED(api->SetValue(&key, &value));
}

bool setSwitch(ICodecAPI* api, const GUID& key, bool on) {
    VARIANT value{};
    value.vt = VT_BOOL;
    value.boolVal = on ? VARIANT_TRUE : VARIANT_FALSE;
    return SUCCEEDED(api->SetValue(&key, &value));
}

bool setRate(ICodecAPI* api, int bitrate, int typeFps, int fps) {
    return setNumber(api, CODECAPI_AVEncCommonMeanBitRate, static_cast<ULONG>(static_cast<qint64>(bitrate) * typeFps / fps))
        && setNumber(api, CODECAPI_AVEncCommonBufferSize, static_cast<ULONG>(bitrate / 8));
}

template <typename Visit>
void forEachNal(QByteArrayView stream, Visit visit) {
    const QByteArrayView start("\0\0\1", 3);
    for (qsizetype at = stream.indexOf(start); at >= 0;) {
        const qsizetype begin = at + start.size();
        at = stream.indexOf(start, begin);
        qsizetype end = at < 0 ? stream.size() : at;
        while (end > begin && !stream[end - 1]) --end;
        if (end > begin) visit(stream.sliced(begin, end - begin));
    }
}

class Bits {
public:
    explicit Bits(QByteArrayView payload) {
        int zeros = 0;
        for (qsizetype i = 0; i < payload.size() && m_size < m_data.size(); ++i) {
            const auto byte = static_cast<uchar>(payload[i]);
            if (zeros >= 2 && byte == 3) {
                zeros = 0;
                continue;
            }
            zeros = byte ? 0 : zeros + 1;
            m_data[m_size++] = byte;
        }
    }

    quint32 read(int count) {
        quint32 value = 0;
        for (int i = 0; i < count; ++i, ++m_at) {
            const size_t byte = m_at / 8;
            value = (value << 1) | (byte < m_size ? (m_data[byte] >> (7 - m_at % 8)) & 1u : 0u);
        }
        return value;
    }

    quint32 golomb() {
        int zeros = 0;
        while (zeros < 31 && !read(1)) ++zeros;
        return (1u << zeros) - 1 + read(zeros);
    }

private:
    std::array<uchar, 64> m_data{};
    size_t m_size{0};
    size_t m_at{0};
};

int frameNumberBits(Bits sps) {
    const quint32 profile = sps.read(8);
    sps.read(16);
    sps.golomb();
    if (profile >= 100) {
        if (sps.golomb() == 3) return 0;
        sps.golomb();
        sps.golomb();
        sps.read(1);
        if (sps.read(1)) return 0;
    }
    const quint32 extraBits = sps.golomb();
    const quint32 order = sps.golomb();
    if (order == 0) {
        sps.golomb();
    } else if (order == 1) {
        sps.read(1);
        sps.golomb();
        sps.golomb();
        for (quint32 left = qMin(sps.golomb(), 255u); left > 0; --left) sps.golomb();
    }
    sps.golomb();
    const bool gapsAllowed = sps.read(1);
    return gapsAllowed || extraBits > 12 ? 0 : static_cast<int>(extraBits) + 4;
}

}

bool VideoCodec::available() { return unavailableReason().isEmpty(); }

QString VideoCodec::name() { return QStringLiteral("Media Foundation"); }

QString VideoCodec::unavailableReason() {
    static const QString reason = probeCodecs();
    return reason;
}

struct H264Decoder::State {
    ComPtr<IMFTransform> transform;
    ComPtr<IMFMediaBuffer> buffer;
    Record::Sample output;
    QRect shown;
    qsizetype stride{0};
    int rows{0};
    qint64 time{0};
    int frameBits{0};
    int lastFrame{-1};
    bool broken{false};

    bool setInput();
    bool selectOutput();
    bool follow(const QByteArray& accessUnit);
    QVideoFrame picture() const;
};

bool H264Decoder::State::setInput() {
    const ComPtr<IMFMediaType> h264 = Record::mediaType(MFMediaType_Video, MFVideoFormat_H264);
    h264->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_MixedInterlaceOrProgressive);
    return SUCCEEDED(transform->SetInputType(0, h264.Get(), 0)) && selectOutput();
}

bool H264Decoder::State::selectOutput() {
    ComPtr<IMFMediaType> type;
    GUID subtype{};
    for (DWORD i = 0; SUCCEEDED(transform->GetOutputAvailableType(0, i, type.ReleaseAndGetAddressOf())); ++i) {
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        if (subtype != MFVideoFormat_I420 && subtype != MFVideoFormat_IYUV) continue;
        if (FAILED(transform->SetOutputType(0, type.Get(), 0))) return false;
        UINT32 width = 0;
        UINT32 height = 0;
        MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
        stride = static_cast<LONG>(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width));
        rows = static_cast<int>(height);
        shown = QRect(0, 0, static_cast<int>(width), static_cast<int>(height));
        MFVideoArea area{};
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), nullptr))) {
            shown = QRect(area.OffsetX.value, area.OffsetY.value, area.Area.cx, area.Area.cy) & shown;
        }
        MFT_OUTPUT_STREAM_INFO info{};
        ComPtr<IMFMediaBuffer> room;
        if (FAILED(transform->GetOutputStreamInfo(0, &info)) || FAILED(Record::media()->buffer(info.cbSize, &room))) {
            return false;
        }
        buffer = room;
        output = Record::bufferSample(buffer.Get());
        return output != nullptr;
    }
    return false;
}

bool H264Decoder::State::follow(const QByteArray& accessUnit) {
    bool parameterSet = false;
    bool sliceSeen = false;
    forEachNal(accessUnit, [&](QByteArrayView nal) {
        const int type = nal[0] & 0x1f;
        if (type == 7) {
            parameterSet = true;
            frameBits = frameNumberBits(Bits(nal.sliced(1)));
            return;
        }
        if ((type != 1 && type != 5) || sliceSeen) return;
        sliceSeen = true;
        if (type == 5) {
            transform->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
            if (broken && parameterSet) {
                transform->SetInputType(0, nullptr, 0);
                setInput();
            }
            broken = false;
        }
        if (!frameBits) return;
        Bits slice(nal.sliced(1));
        slice.golomb();
        slice.golomb();
        slice.golomb();
        const int frame = static_cast<int>(slice.read(frameBits));
        if (type != 5 && (lastFrame < 0 || (frame != lastFrame && frame != (lastFrame + 1) % (1 << frameBits)))) broken = true;
        if (nal[0] & 0x60) lastFrame = frame;
    });
    return sliceSeen;
}

QVideoFrame H264Decoder::State::picture() const {
    QVideoFrame frame(QVideoFrameFormat(shown.size(), QVideoFrameFormat::Format_YUV420P));
    BYTE* data = nullptr;
    if (!frame.map(QVideoFrame::WriteOnly) || FAILED(buffer->Lock(&data, nullptr, nullptr))) return {};
    const BYTE* chroma = data + stride * rows;
    const auto copy = [&frame](int plane, const BYTE* from, qsizetype pitch, QSize size) {
        for (int y = 0; y < size.height(); ++y) {
            std::memcpy(frame.bits(plane) + y * frame.bytesPerLine(plane), from + y * pitch, static_cast<size_t>(size.width()));
        }
    };
    const QSize half = shown.size() / 2;
    const qsizetype offset = (shown.y() / 2) * (stride / 2) + shown.x() / 2;
    copy(0, data + shown.y() * stride + shown.x(), stride, shown.size());
    copy(1, chroma + offset, stride / 2, half);
    copy(2, chroma + (stride / 2) * (rows / 2) + offset, stride / 2, half);
    buffer->Unlock();
    frame.unmap();
    return frame;
}

H264Decoder::H264Decoder() {
    if (!VideoCodec::available()) return;
    auto state = std::make_unique<State>();
    state->transform = createTransform(__uuidof(CMSH264DecoderMFT));
    ComPtr<IMFAttributes> options;
    if (!state->transform || FAILED(state->transform->GetAttributes(&options))) return;
    options->SetUINT32(CODECAPI_AVLowLatencyMode, TRUE);
    options->SetUINT32(CODECAPI_AVDecNumWorkerThreads, 1);
    if (!state->setInput()) return;
    m_decoder = std::move(state);
}

H264Decoder::~H264Decoder() = default;

QVideoFrame H264Decoder::decode(const QByteArray& accessUnit, bool* damaged) {
    if (damaged) *damaged = false;
    if (!m_decoder || accessUnit.isEmpty()) return {};
    State& s = *m_decoder;
    const bool sliced = s.follow(accessUnit);

    ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    const Record::Sample input = Record::memorySample(accessUnit.size(), &data, buffer);
    if (!input) return {};
    std::memcpy(data, accessUnit.constData(), static_cast<size_t>(accessUnit.size()));
    buffer->Unlock();
    input->SetSampleTime(s.time);
    s.time += Record::kSecond / Record::kHardwareFps;
    HRESULT result = s.transform->ProcessInput(0, input.Get(), 0);

    QVideoFrame frame;
    while (SUCCEEDED(result)) {
        s.buffer->SetCurrentLength(0);
        MFT_OUTPUT_DATA_BUFFER out{};
        out.pSample = s.output.Get();
        DWORD status = 0;
        result = s.transform->ProcessOutput(0, 1, &out, &status);
        if (out.pEvents) out.pEvents->Release();
        if (result == MF_E_TRANSFORM_STREAM_CHANGE) {
            result = s.selectOutput() ? S_OK : E_FAIL;
        } else if (SUCCEEDED(result)) {
            if (MFGetAttributeUINT32(s.output.Get(), MFSampleExtension_FrameCorruption, 0)) s.broken = true;
            frame = s.picture();
        }
    }
    const bool failed = result != MF_E_TRANSFORM_NEED_MORE_INPUT;
    if (failed) s.transform->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
    if (failed || (sliced && !frame.isValid())) s.broken = true;
    if (damaged) *damaged = s.broken;
    return frame;
}

struct H264Encoder::State {
    ComPtr<IMFTransform> transform;
    ComPtr<ICodecAPI> api;
    ComPtr<IMFMediaBuffer> buffer;
    Record::Sample output;
    int typeFps{0};
    qint64 time{0};
};

H264Encoder::H264Encoder() = default;

H264Encoder::~H264Encoder() = default;

bool H264Encoder::open(QSize size, int fps, int bitrate, bool screenContent) {
    close();
    if (size.width() < 16 || size.height() < 16 || (size.width() | size.height()) & 1) return false;
    if (fps <= 0 || bitrate <= 0 || !VideoCodec::available()) return false;
    auto state = std::make_unique<State>();
    state->transform = createTransform(__uuidof(CMSH264EncoderMFT));
    if (!state->transform
        || FAILED(state->transform->QueryInterface(IID_ICodecAPI, reinterpret_cast<void**>(state->api.GetAddressOf())))) {
        return false;
    }
    state->typeFps = fps;

    ICodecAPI* api = state->api.Get();
    const ULONG mode = screenContent ? eAVEncCommonRateControlMode_UnconstrainedVBR : eAVEncCommonRateControlMode_CBR;
    if (!setNumber(api, CODECAPI_AVEncCommonRateControlMode, mode)
        || !setRate(api, bitrate, fps, fps)
        || !setSwitch(api, CODECAPI_AVLowLatencyMode, true)
        || !setNumber(api, CODECAPI_AVEncMPVGOPSize, kGopSize)) {
        return false;
    }
    setNumber(api, CODECAPI_AVEncMPVDefaultBPictureCount, 0);
    setSwitch(api, CODECAPI_AVEncH264CABACEnable, false);
    setNumber(api, CODECAPI_AVEncNumWorkerThreads, 1);
    if (screenContent) setNumber(api, CODECAPI_AVEncVideoMinQP, kScreenMinQp);

    const ComPtr<IMFMediaType> h264 = Record::videoType(MFVideoFormat_H264, size, fps);
    h264->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate));
    h264->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_ConstrainedBase);
    const ComPtr<IMFMediaType> i420 = Record::videoType(MFVideoFormat_IYUV, size, fps);
    i420->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(size.width()));
    if (FAILED(state->transform->SetOutputType(0, h264.Get(), 0))
        || FAILED(state->transform->SetInputType(0, i420.Get(), 0))) {
        return false;
    }

    MFT_OUTPUT_STREAM_INFO info{};
    if (FAILED(state->transform->GetOutputStreamInfo(0, &info))
        || FAILED(Record::media()->buffer(qMax<DWORD>(info.cbSize, size.width() * size.height() * 3 / 2),
                                          state->buffer.GetAddressOf()))) {
        return false;
    }
    state->output = Record::bufferSample(state->buffer.Get());
    if (!state->output) return false;
    m_encoder = std::move(state);
    m_size = size;
    return true;
}

bool H264Encoder::retune(int fps, int bitrate) {
    if (!m_encoder || fps <= 0 || bitrate <= 0) return false;
    return setRate(m_encoder->api.Get(), bitrate, m_encoder->typeFps, fps);
}

void H264Encoder::close() {
    m_encoder.reset();
    m_size = {};
}

QByteArray H264Encoder::encodeI420(const QByteArray& i420, qint64, bool forceKey, bool* isKey) {
    if (isKey) *isKey = false;
    const qsizetype bytes = static_cast<qsizetype>(m_size.width()) * m_size.height() * 3 / 2;
    if (!m_encoder || i420.size() < bytes) return {};
    State& s = *m_encoder;
    if (forceKey) setNumber(s.api.Get(), CODECAPI_AVEncVideoForceKeyFrame, 1);

    ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    const Record::Sample input = Record::memorySample(bytes, &data, buffer);
    if (!input) return {};
    std::memcpy(data, i420.constData(), static_cast<size_t>(bytes));
    buffer->Unlock();
    input->SetSampleTime(s.time);
    input->SetSampleDuration(Record::kSecond / s.typeFps);
    s.time += Record::kSecond / s.typeFps;
    if (FAILED(s.transform->ProcessInput(0, input.Get(), 0))) return {};

    QByteArray out;
    bool key = false;
    for (;;) {
        s.buffer->SetCurrentLength(0);
        MFT_OUTPUT_DATA_BUFFER produced{};
        produced.pSample = s.output.Get();
        DWORD status = 0;
        const HRESULT result = s.transform->ProcessOutput(0, 1, &produced, &status);
        if (produced.pEvents) produced.pEvents->Release();
        if (FAILED(result)) break;
        DWORD length = 0;
        if (FAILED(s.buffer->Lock(&data, nullptr, &length))) break;
        forEachNal(QByteArrayView(data, static_cast<qsizetype>(length)), [&](QByteArrayView nal) {
            const int type = nal[0] & 0x1f;
            if (type != 1 && type != 5 && type != 7 && type != 8) return;
            key = key || type == 5;
            out.append("\0\0\0\1", 4);
            out.append(nal);
        });
        s.buffer->Unlock();
    }
    if (isKey) *isKey = key;
    return out;
}

}
