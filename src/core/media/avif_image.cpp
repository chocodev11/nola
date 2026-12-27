#define QT_STATICPLUGIN
#include "avif_image.h"

#ifdef ZALOS_HAS_AVIF
#include <QColorSpace>
#include <QImageIOPlugin>
#include <QSize>
#include <QVariant>
#include <QtPlugin>
#include <avif/avif.h>
#include <memory>
#endif

namespace Zalos::Core::Media {

#ifdef ZALOS_HAS_AVIF
namespace {

constexpr int kThreads = 2;
constexpr int kEncodeSpeed = 6;
constexpr uint32_t kMaxPixels = 64 * 1000 * 1000;

}
#endif

bool isAvif(const QByteArray& head) {
#ifdef ZALOS_HAS_AVIF
    const avifROData data{reinterpret_cast<const uint8_t*>(head.constData()), static_cast<size_t>(head.size())};
    return avifPeekCompatibleFileType(&data) == AVIF_TRUE;
#else
    Q_UNUSED(head)
    return false;
#endif
}

bool canEncodeAvif() {
#ifdef ZALOS_HAS_AVIF
    return avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_ENCODE) != nullptr;
#else
    return false;
#endif
}

std::optional<QByteArray> encodeAvif(const QImage& image, int quality) {
#ifdef ZALOS_HAS_AVIF
    const QColorSpace space = image.colorSpace();
    if (image.isNull() || image.format() == QImage::Format_CMYK8888
        || (space.isValid() && space.colorModel() != QColorSpace::ColorModel::Rgb)) {
        return std::nullopt;
    }
    const QImage pixels = image.convertToFormat(QImage::Format_RGB888);
    const std::unique_ptr<avifImage, decltype(&avifImageDestroy)> frame(
        avifImageCreate(pixels.width(), pixels.height(), 8, AVIF_PIXEL_FORMAT_YUV420), &avifImageDestroy);
    const std::unique_ptr<avifEncoder, decltype(&avifEncoderDestroy)> encoder(avifEncoderCreate(), &avifEncoderDestroy);
    if (pixels.isNull() || !frame || !encoder) return std::nullopt;

    frame->yuvRange = AVIF_RANGE_FULL;
    frame->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT601;
    const QByteArray icc = space.isValid() ? space.iccProfile() : QByteArray();
    if (icc.isEmpty()) {
        frame->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
        frame->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB;
    } else if (avifImageSetProfileICC(frame.get(), reinterpret_cast<const uint8_t*>(icc.constData()),
                                      static_cast<size_t>(icc.size())) != AVIF_RESULT_OK) {
        return std::nullopt;
    }

    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, frame.get());
    rgb.format = AVIF_RGB_FORMAT_RGB;
    rgb.pixels = const_cast<uint8_t*>(pixels.constBits());
    rgb.rowBytes = static_cast<uint32_t>(pixels.bytesPerLine());
    if (avifImageRGBToYUV(frame.get(), &rgb) != AVIF_RESULT_OK) return std::nullopt;

    encoder->quality = quality;
    encoder->speed = kEncodeSpeed;
    encoder->maxThreads = kThreads;
    avifRWData output = AVIF_DATA_EMPTY;
    std::optional<QByteArray> bytes;
    if (avifEncoderWrite(encoder.get(), frame.get(), &output) == AVIF_RESULT_OK) {
        bytes = QByteArray(reinterpret_cast<const char*>(output.data), static_cast<qsizetype>(output.size));
    }
    avifRWDataFree(&output);
    return bytes;
#else
    Q_UNUSED(image)
    Q_UNUSED(quality)
    return std::nullopt;
#endif
}

}

#ifdef ZALOS_HAS_AVIF

using namespace Zalos::Core::Media;

class AvifImageHandler final : public QImageIOHandler {
public:
    bool canRead() const override {
        if (!m_decoder && !isAvif(device()->peek(kAvifHeadBytes))) return false;
        setFormat("avif");
        return true;
    }

    bool read(QImage* image) override {
        if (!parse() || avifDecoderNextImage(m_decoder.get()) != AVIF_RESULT_OK) return false;
        const avifImage* source = m_decoder->image;
        const QImage::Format format = m_decoder->alphaPresent ? QImage::Format_RGBA8888 : QImage::Format_RGBX8888;
        if (!allocateImage(imageSize(), format, image)) return false;
        avifRGBImage rgb;
        avifRGBImageSetDefaults(&rgb, source);
        rgb.depth = 8;
        rgb.maxThreads = kThreads;
        rgb.pixels = image->bits();
        rgb.rowBytes = static_cast<uint32_t>(image->bytesPerLine());
        if (avifImageYUVToRGB(source, &rgb) != AVIF_RESULT_OK) return false;
        if (source->icc.size > 0) {
            const QColorSpace space = QColorSpace::fromIccProfile(QByteArray(
                reinterpret_cast<const char*>(source->icc.data), static_cast<qsizetype>(source->icc.size)));
            if (space.isValid()) image->setColorSpace(space);
        }
        return true;
    }

    bool supportsOption(ImageOption option) const override { return option == Size; }

    QVariant option(ImageOption option) const override {
        if (option != Size || !parse()) return {};
        return imageSize();
    }

private:
    QSize imageSize() const {
        return QSize(static_cast<int>(m_decoder->image->width), static_cast<int>(m_decoder->image->height));
    }

    bool parse() const {
        if (m_decoder) return true;
        m_data = device()->readAll();
        Decoder decoder(avifDecoderCreate(), &avifDecoderDestroy);
        if (!decoder) return false;
        decoder->maxThreads = kThreads;
        decoder->imageSizeLimit = kMaxPixels;
        if (avifDecoderSetIOMemory(decoder.get(), reinterpret_cast<const uint8_t*>(m_data.constData()),
                                   static_cast<size_t>(m_data.size())) != AVIF_RESULT_OK
            || avifDecoderParse(decoder.get()) != AVIF_RESULT_OK) {
            return false;
        }
        m_decoder = std::move(decoder);
        return true;
    }

    using Decoder = std::unique_ptr<avifDecoder, decltype(&avifDecoderDestroy)>;
    mutable QByteArray m_data;
    mutable Decoder m_decoder{nullptr, &avifDecoderDestroy};
};

class AvifImagePlugin final : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "avif.json")

public:
    Capabilities capabilities(QIODevice* device, const QByteArray& format) const override {
        if (format == "avif") return CanRead;
        if (!format.isEmpty() || !device || !device->isReadable() || !isAvif(device->peek(kAvifHeadBytes))) return {};
        return CanRead;
    }

    QImageIOHandler* create(QIODevice* device, const QByteArray&) const override {
        auto* handler = new AvifImageHandler;
        handler->setDevice(device);
        return handler;
    }
};

Q_IMPORT_PLUGIN(AvifImagePlugin)

#include "avif_image.moc"

#endif
