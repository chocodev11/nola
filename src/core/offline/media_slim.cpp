#include "media_slim.h"
#include "core/media/avif_image.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLibrary>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <filesystem>
#include <system_error>

#ifdef ZALOS_HAS_TURBOJPEG
#include <turbojpeg.h>
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mftransform.h>
#else
#include <unistd.h>
#endif

namespace Zalos::Core::Offline::Slim {

namespace {

constexpr qint64 kMaxPhotoBytes = 32LL * 1024 * 1024;
constexpr double kWorthwhileRatio = 0.85;
constexpr double kPhotoWorthwhileRatio = 0.8;
constexpr int kPhotoQuality = 60;

struct ToolRun {
    bool ok{false};
    QString log;
};

ToolRun runTool(const QString& program, const QStringList& arguments, const Cancelled& cancelled) {
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments* created) { created->flags |= IDLE_PRIORITY_CLASS; });
#else
    process.setChildProcessModifier([]() { [[maybe_unused]] const int level = ::nice(19); });
#endif
    process.start(program, arguments);
    while (!process.waitForFinished(200)) {
        if (process.state() == QProcess::NotRunning) return {};
        if (!cancelled->load()) continue;
        process.kill();
        process.waitForFinished();
        return {};
    }
    return {process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
            QString::fromUtf8(process.readAllStandardError())};
}

QStringList inputArguments(const QString& path) {
    return {QStringLiteral("-protocol_whitelist"), QStringLiteral("file"), QStringLiteral("-f"), QStringLiteral("mov"),
            QStringLiteral("-noautorotate"), QStringLiteral("-threads"), QStringLiteral("2"), QStringLiteral("-i"), path};
}

QStringList encoderArguments(Encoder encoder) {
    const QStringList timing{QStringLiteral("-fps_mode"), QStringLiteral("passthrough"),
                             QStringLiteral("-enc_time_base"), QStringLiteral("demux")};
    if (encoder == Encoder::Nvenc) {
        return QStringList{QStringLiteral("-c:v"), QStringLiteral("hevc_nvenc"), QStringLiteral("-preset"), QStringLiteral("p7"),
                           QStringLiteral("-tune"), QStringLiteral("uhq"), QStringLiteral("-multipass"), QStringLiteral("fullres"),
                           QStringLiteral("-spatial-aq"), QStringLiteral("1"), QStringLiteral("-temporal-aq"), QStringLiteral("1"),
                           QStringLiteral("-rc"), QStringLiteral("vbr"), QStringLiteral("-b:v"), QStringLiteral("0"),
                           QStringLiteral("-cq"), QStringLiteral("34")} + timing;
    }
    if (encoder == Encoder::MediaFoundation) {
        return QStringList{QStringLiteral("-c:v"), QStringLiteral("hevc_mf"), QStringLiteral("-hw_encoding"), QStringLiteral("1"),
                           QStringLiteral("-rate_control"), QStringLiteral("quality"), QStringLiteral("-quality"), QStringLiteral("50"),
                           QStringLiteral("-pix_fmt"), QStringLiteral("nv12")} + timing;
    }
    return QStringList{QStringLiteral("-c:v"), QStringLiteral("libx265"), QStringLiteral("-preset"), QStringLiteral("medium"),
                       QStringLiteral("-x265-params"), QStringLiteral("pools=2:log-level=error"),
                       QStringLiteral("-crf"), QStringLiteral("26")} + timing;
}

bool playsHevc() {
#ifdef Q_OS_WIN
    using EnumTransforms = HRESULT(WINAPI*)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO*, const MFT_REGISTER_TYPE_INFO*,
                                            IMFActivate***, UINT32*);
    const auto enumTransforms = reinterpret_cast<EnumTransforms>(QLibrary::resolve(QStringLiteral("mfplat"), "MFTEnumEx"));
    if (!enumTransforms) return false;
    const MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, MFVideoFormat_HEVC};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    if (FAILED(enumTransforms(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_ALL, &input, nullptr, &found, &count))) return false;
    for (UINT32 i = 0; i < count; ++i) found[i]->Release();
    CoTaskMemFree(found);
    return count > 0;
#else
    return true;
#endif
}

bool endsWithPicture(const QByteArray& jpeg) {
    const auto at = [&jpeg](qsizetype i) { return static_cast<unsigned char>(jpeg.at(i)); };
    qsizetype i = 2;
    while (i + 2 <= jpeg.size()) {
        const unsigned char marker = at(i + 1);
        if (at(i) != 0xFF || marker == 0xFF) {
            ++i;
        } else if (marker == 0xD9) {
            return i + 2 == jpeg.size();
        } else if (marker <= 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            i += 2;
        } else {
            if (i + 4 > jpeg.size()) return false;
            i += 2 + (at(i + 2) << 8) + at(i + 3);
        }
    }
    return false;
}

Result shrinkPhoto(const Job& job) {
    QFile file(job.path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    Result result;
    result.originalSize = file.size();
    if (result.originalSize > kMaxPhotoBytes) return result;
    const QByteArray bytes = file.readAll();
    if (!bytes.startsWith("\xFF\xD8\xFF") || !endsWithPicture(bytes)) return result;
    file.seek(0);
    QImageReader reader(&file, "jpeg");
    reader.setAutoTransform(true);
    const auto slim = Media::encodeAvif(reader.read(), kPhotoQuality);
    if (!slim || double(slim->size()) > double(result.originalSize) * kPhotoWorthwhileRatio) return result;
    QFile out(job.tempPath);
    if (out.open(QIODevice::WriteOnly) && out.write(*slim) == slim->size() && out.flush()) result.slimSize = slim->size();
    return result;
}

Result checkContent(const Job& job) {
    QFile file(job.path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    Result result;
    result.originalSize = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (job.kind != QLatin1String("photos") || file.size() > kMaxPhotoBytes) {
        if (!hash.addData(&file)) return {};
        result.contentHash = QString::fromLatin1(hash.result().toHex());
        return result;
    }
    const QByteArray bytes = file.readAll();
    hash.addData(bytes);
    result.contentHash = QString::fromLatin1(hash.result().toHex());
    if (const auto slim = optimizedJpeg(bytes)) {
        QFile out(job.tempPath);
        if (out.open(QIODevice::WriteOnly) && out.write(*slim) == slim->size() && out.flush()) result.slimSize = slim->size();
    }
    return result;
}

Result reencode(const Job& job, const Cancelled& cancelled) {
    Result result;
    result.originalSize = QFileInfo(job.path).size();
    const QStringList quiet{QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-nostats")};
    static const QRegularExpression h264(QStringLiteral("Video: h264\\b"));
    static const QRegularExpression underTwentyMinutes(QStringLiteral("Duration: 00:[01]\\d:"));
    const QString about = runTool(job.ffmpeg, quiet + inputArguments(job.path), cancelled).log;
    if (!about.contains(h264) || !about.contains(underTwentyMinutes)) return result;
    if (job.encoder == Encoder::MediaFoundation
        && (about.contains(QLatin1String("yuvj420p")) || about.contains(QLatin1String("(pc")))) {
        return result;
    }

    const bool encoded = runTool(job.ffmpeg, quiet
        + QStringList{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-xerror"), QStringLiteral("-y")}
        + inputArguments(job.path)
        + QStringList{QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-map"), QStringLiteral("0:a?"),
                      QStringLiteral("-c:a"), QStringLiteral("copy")}
        + encoderArguments(job.encoder)
        + QStringList{QStringLiteral("-tag:v"), QStringLiteral("hvc1"), QStringLiteral("-movflags"),
                      QStringLiteral("+faststart"), QStringLiteral("-f"), QStringLiteral("mp4"), job.tempPath},
        cancelled).ok;
    const qint64 slimSize = QFileInfo(job.tempPath).size();
    if (encoded && slimSize > 0 && double(slimSize) <= double(result.originalSize) * kWorthwhileRatio) result.slimSize = slimSize;
    return result;
}

}

std::optional<QByteArray> optimizedJpeg(const QByteArray& jpeg) {
#ifdef ZALOS_HAS_TURBOJPEG
    constexpr int kMaxPixels = 64 * 1000 * 1000;
    if (!jpeg.startsWith("\xFF\xD8\xFF") || !endsWithPicture(jpeg)) return std::nullopt;
    const std::unique_ptr<void, void (*)(tjhandle)> codec(tj3Init(TJINIT_TRANSFORM), &tj3Destroy);
    if (!codec) return std::nullopt;
    tj3Set(codec.get(), TJPARAM_STOPONWARNING, 1);
    tj3Set(codec.get(), TJPARAM_SCANLIMIT, 500);
    tj3Set(codec.get(), TJPARAM_MAXPIXELS, kMaxPixels);
    tjtransform transform{};
    transform.op = TJXOP_NONE;
    transform.options = TJXOPT_OPTIMIZE;
    unsigned char* out = nullptr;
    size_t outSize = 0;
    QByteArray slim;
    if (tj3Transform(codec.get(), reinterpret_cast<const unsigned char*>(jpeg.constData()), size_t(jpeg.size()), 1, &out, &outSize,
                     &transform) == 0) {
        slim = QByteArray(reinterpret_cast<const char*>(out), qsizetype(outSize));
    }
    tj3Free(out);
    if (slim.isEmpty() || slim.size() >= jpeg.size()) return std::nullopt;
    return slim;
#else
    Q_UNUSED(jpeg);
    return std::nullopt;
#endif
}

VideoTools findVideoTools() {
    VideoTools tools;
    tools.plays = playsHevc();
#ifdef Q_OS_WIN
    const QStringList programs{QCoreApplication::applicationDirPath() + QStringLiteral("/ffmpeg.exe"),
                               QStandardPaths::findExecutable(QStringLiteral("ffmpeg"))};
    constexpr Encoder kEncoders[] = {Encoder::Nvenc, Encoder::MediaFoundation, Encoder::X265};
#else
    const QStringList programs{QStandardPaths::findExecutable(QStringLiteral("ffmpeg"))};
    constexpr Encoder kEncoders[] = {Encoder::Nvenc, Encoder::X265};
#endif
    const auto never = std::make_shared<std::atomic_bool>(false);
    const QStringList quiet{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-nostdin")};
    const QStringList picture{QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=s=256x256:d=0.2")};
    const QStringList discard{QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")};
    for (const QString& program : programs) {
        if (!QFileInfo(program).isFile()) continue;
        for (const Encoder encoder : kEncoders) {
            if (!runTool(program, quiet + picture + encoderArguments(encoder) + discard, never).ok) continue;
            tools.ffmpeg = program;
            tools.encoder = encoder;
            return tools;
        }
    }
    return tools;
}

Result shrink(const Job& job, const Cancelled& cancelled) {
    const Result result = job.task == Task::Video ? reencode(job, cancelled)
        : job.task == Task::Photo ? shrinkPhoto(job)
                                  : checkContent(job);
    if (result.slimSize == 0) QFile::remove(job.tempPath);
    return result;
}

bool linkFile(const QString& source, const QString& target) {
    std::error_code error;
    std::filesystem::create_hard_link(QFileInfo(source).filesystemFilePath(), QFileInfo(target).filesystemFilePath(), error);
    return !error;
}

bool moveOver(const QString& source, const QString& target) {
    std::error_code error;
    std::filesystem::rename(QFileInfo(source).filesystemFilePath(), QFileInfo(target).filesystemFilePath(), error);
    return !error;
}

bool runningOnBattery() {
#ifdef Q_OS_WIN
    SYSTEM_POWER_STATUS status{};
    return GetSystemPowerStatus(&status) && status.ACLineStatus == 0;
#else
    return false;
#endif
}

}
