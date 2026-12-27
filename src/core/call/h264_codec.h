#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>
#include <QVideoFrame>

#ifdef Q_OS_WIN
#include <memory>
#else
class ISVCDecoder;
class ISVCEncoder;
#endif

namespace Zalos::Core::Call {

struct VideoCodec {
    static bool available();
    static QString name();
    static QString unavailableReason();
};

#ifndef Q_OS_WIN
class OpenH264 {
public:
    static OpenH264& instance();

    bool available() const { return m_createDecoder != nullptr; }
    QString unavailableReason() const { return m_error; }
    QString version() const { return m_version; }

    ISVCDecoder* createDecoder() const;
    void destroyDecoder(ISVCDecoder* decoder) const;
    ISVCEncoder* createEncoder() const;
    void destroyEncoder(ISVCEncoder* encoder) const;

private:
    OpenH264();
    void* m_handle{nullptr};
    QString m_error;
    QString m_version;
    using CreateDecoderFn = long (*)(ISVCDecoder**);
    using DestroyDecoderFn = void (*)(ISVCDecoder*);
    using CreateEncoderFn = int (*)(ISVCEncoder**);
    using DestroyEncoderFn = void (*)(ISVCEncoder*);
    CreateDecoderFn m_createDecoder{nullptr};
    DestroyDecoderFn m_destroyDecoder{nullptr};
    CreateEncoderFn m_createEncoder{nullptr};
    DestroyEncoderFn m_destroyEncoder{nullptr};
};
#endif

class H264Decoder {
public:
    H264Decoder();
    ~H264Decoder();
    H264Decoder(const H264Decoder&) = delete;
    H264Decoder& operator=(const H264Decoder&) = delete;

    bool isOpen() const { return m_decoder != nullptr; }
    QVideoFrame decode(const QByteArray& accessUnit, bool* damaged = nullptr);

private:
#ifdef Q_OS_WIN
    struct State;
    std::unique_ptr<State> m_decoder;
#else
    ISVCDecoder* m_decoder{nullptr};
#endif
};

class H264Encoder {
public:
    H264Encoder();
    ~H264Encoder();
    H264Encoder(const H264Encoder&) = delete;
    H264Encoder& operator=(const H264Encoder&) = delete;

    bool open(QSize size, int fps, int bitrate, bool screenContent = false);
    bool retune(int fps, int bitrate);
    void close();
    bool isOpen() const { return m_encoder != nullptr; }
    QSize size() const { return m_size; }

    QByteArray encodeI420(const QByteArray& i420, qint64 timestampMs, bool forceKey, bool* isKey = nullptr);

private:
#ifdef Q_OS_WIN
    struct State;
    std::unique_ptr<State> m_encoder;
#else
    ISVCEncoder* m_encoder{nullptr};
    int m_bitrate{0};
    QByteArray m_picStorage;
    QByteArray m_infoStorage;
#endif
    QSize m_size;
};

bool imageToI420Into(const QImage& source, QSize size, QByteArray& out);
bool frameToI420Into(const QVideoFrame& frame, QSize size, QByteArray& out);
QByteArray imageToI420(const QImage& source, QSize size);
QByteArray frameToI420(const QVideoFrame& frame, QSize size);

}
