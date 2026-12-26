#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QRasterWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string_view>

#include "helper_main.h"
#include "platform/helper_process.h"
#include "platform/win/record_helper.h"
#include "platform/win/record_media.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace Record = Zalos::Core::Platform::Record;
using Zalos::Core::Platform::HelperChannel;
using Zalos::Core::Platform::HelperProcess;

namespace {

constexpr double kTwoPi = 6.283185307179586;
constexpr qint64 kMs = Record::kSecond / 1000;

QImage picture(QSize size, int step) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QPainter painter(&image);
    painter.fillRect(0, 0, size.width(), size.height() / 2, Qt::red);
    painter.fillRect((step * 8) % qMax(1, size.width() - 32), size.height() / 2 - 16, 32, 32, Qt::white);
    return image;
}

QByteArray tone(qint64 first, qint64 count) {
    QByteArray pcm(count * 2, '\0');
    for (qint64 i = 0; i < count; ++i) {
        const auto sample = static_cast<qint16>(8000 * std::sin(kTwoPi * 440 * static_cast<double>(first + i) / Record::kSampleRate));
        std::memcpy(pcm.data() + i * 2, &sample, 2);
    }
    return pcm;
}

class SyntheticScreen : public Record::Screen {
public:
    SyntheticScreen(QSize size, bool still) : m_size(size), m_still(still) {}

    QSize size() const override { return m_size; }

    Grab grab(QImage& into) override {
        if (m_still && m_step > 0) return Grab::Same;
        into = picture(m_size, m_step++);
        return Grab::Fresh;
    }

private:
    QSize m_size;
    bool m_still;
    int m_step{0};
};

class SyntheticMicrophone : public Record::Microphone {
public:
    QByteArray read() override {
        const std::chrono::duration<double> since = std::chrono::steady_clock::now() - m_started;
        const auto wanted = static_cast<qint64>(since.count() * Record::kSampleRate);
        const QByteArray pcm = tone(m_given, wanted - m_given);
        m_given = wanted;
        return pcm;
    }

private:
    std::chrono::steady_clock::time_point m_started{std::chrono::steady_clock::now()};
    qint64 m_given{0};
};

Record::Devices syntheticDevices() {
    return {[](const QCborMap& request) -> std::unique_ptr<Record::Screen> {
                return std::make_unique<SyntheticScreen>(
                    QSize(static_cast<int>(request[QStringLiteral("w")].toInteger()),
                          static_cast<int>(request[QStringLiteral("h")].toInteger())),
                    request[QStringLiteral("still")].toBool());
            },
            []() -> std::unique_ptr<Record::Microphone> { return std::make_unique<SyntheticMicrophone>(); }};
}

bool writeClip(const QString& path, int seconds, bool sound) {
    Record::Mp4Writer writer;
    if (!writer.open(path, QSize(640, 360), 15, Record::kDefaultBitrate, sound)) return false;
    for (int i = 0; i < seconds * 15; ++i) {
        const qint64 at = i * Record::kSecond / 15;
        if (!writer.video(at, picture(QSize(640, 360), i))) return false;
        if (sound && !writer.audio(at, tone(i * Record::kSampleRate / 15, Record::kSampleRate / 15))) return false;
    }
    return writer.finish(seconds * Record::kSecond);
}

QImage firstFrame(const QString& path) {
    using Microsoft::WRL::ComPtr;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    ComPtr<IMFAttributes> options;
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> wanted;
    ComPtr<IMFMediaType> given;
    ComPtr<IMFSample> sample;
    ComPtr<IMFMediaBuffer> buffer;
    MFCreateAttributes(&options, 1);
    options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    const QString native = QDir::toNativeSeparators(path);
    if (FAILED(MFCreateSourceReaderFromURL(reinterpret_cast<const wchar_t*>(native.utf16()), options.Get(), &reader))) return {};
    MFCreateMediaType(&wanted);
    wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    const auto video = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    DWORD flags = 0;
    LONGLONG at = 0;
    if (FAILED(reader->SetCurrentMediaType(video, nullptr, wanted.Get()))
        || FAILED(reader->ReadSample(video, 0, nullptr, &flags, &at, &sample)) || !sample
        || FAILED(reader->GetCurrentMediaType(video, &given)) || FAILED(sample->ConvertToContiguousBuffer(&buffer))) {
        return {};
    }
    UINT32 width = 0;
    UINT32 height = 0;
    MFGetAttributeSize(given.Get(), MF_MT_FRAME_SIZE, &width, &height);
    QImage image(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGB32);
    ComPtr<IMF2DBuffer> flat;
    BYTE* top = nullptr;
    LONG pitch = 0;
    const bool planar = SUCCEEDED(buffer.As(&flat)) && SUCCEEDED(flat->Lock2D(&top, &pitch));
    if (!planar) {
        if (FAILED(buffer->Lock(&top, nullptr, nullptr))) return {};
        pitch = static_cast<LONG>(MFGetAttributeUINT32(given.Get(), MF_MT_DEFAULT_STRIDE, width * 4));
        if (pitch < 0) top -= static_cast<qptrdiff>(height - 1) * pitch;
    }
    for (int y = 0; y < image.height(); ++y) {
        std::memcpy(image.scanLine(y), top + static_cast<qptrdiff>(y) * pitch, static_cast<size_t>(width) * 4);
    }
    if (planar) flat->Unlock2D();
    else buffer->Unlock();
    return image;
}

QCborMap command(const QString& name) {
    return {{QStringLiteral("cmd"), name}};
}

QCborMap eventNamed(const QSignalSpy& spy, const QString& name) {
    for (const QList<QVariant>& arguments : spy) {
        const QCborMap map = arguments.at(0).value<QCborMap>();
        if (map[QStringLiteral("event")].toString() == name) return map;
    }
    return {};
}

qint64 recordedMs(const QSignalSpy& spy) {
    qint64 ms = 0;
    for (const QList<QVariant>& arguments : spy) {
        const QCborMap map = arguments.at(0).value<QCborMap>();
        if (map[QStringLiteral("event")].toString() == QLatin1String("progress")) ms = map[QStringLiteral("ms")].toInteger();
    }
    return ms;
}

}

class TestScreenRecorder : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(m_folder.isValid()); }

    void outputFitsTheLimit_data() {
        QTest::addColumn<QSize>("source");
        QTest::addColumn<QSize>("output");
        QTest::newRow("4k") << QSize(3840, 2160) << QSize(1920, 1080);
        QTest::newRow("portrait") << QSize(1440, 2560) << QSize(1080, 1920);
        QTest::newRow("odd") << QSize(641, 361) << QSize(640, 360);
        QTest::newRow("tiny") << QSize(10, 10) << QSize(64, 64);
        QTest::newRow("wide") << QSize(3440, 1440) << QSize(1920, 802);
    }

    void outputFitsTheLimit() {
        QFETCH(QSize, source);
        QFETCH(QSize, output);
        QCOMPARE(Record::outputSize(source), output);
    }

    void writesAPlayableMp4() {
        const QString path = m_folder.filePath(QStringLiteral("clip.mp4"));
        QVERIFY(writeClip(path, 3, true));
        const std::optional<Record::Movie> movie = Record::probe(path);
        QVERIFY(movie);
        QCOMPARE(movie->size, QSize(640, 360));
        QVERIFY(movie->h264);
        QVERIFY(movie->audio);
        QVERIFY(movie->aac);
        QVERIFY2(qAbs(movie->duration - 3 * Record::kSecond) < 300 * kMs, qPrintable(QString::number(movie->duration)));

        const QImage frame = firstFrame(path);
        QVERIFY(!frame.isNull());
        QVERIFY(qRed(frame.pixel(20, 20)) > 150 && qBlue(frame.pixel(20, 20)) < 100);
        QVERIFY(qBlue(frame.pixel(20, 340)) > 150 && qRed(frame.pixel(20, 340)) < 100);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        qInfo("index before picture data: %s", bytes.indexOf("moov") < bytes.indexOf("mdat") ? "yes" : "no");
    }

    void writesNoSoundTrackWithoutSound() {
        const QString path = m_folder.filePath(QStringLiteral("silent.mp4"));
        QVERIFY(writeClip(path, 1, false));
        const std::optional<Record::Movie> movie = Record::probe(path);
        QVERIFY(movie);
        QVERIFY(!movie->audio);
    }

    void trimKeepsTheAskedPart() {
        const QString source = m_folder.filePath(QStringLiteral("long.mp4"));
        const QString output = m_folder.filePath(QStringLiteral("cut.mp4"));
        QVERIFY(writeClip(source, 4, true));
        QVERIFY(Record::trim(source, output, Record::kSecond, 3 * Record::kSecond));
        const std::optional<Record::Movie> movie = Record::probe(output);
        QVERIFY(movie);
        QCOMPARE(movie->size, QSize(640, 360));
        QVERIFY(movie->h264);
        QVERIFY(movie->aac);
        QVERIFY2(qAbs(movie->duration - 2 * Record::kSecond) < 300 * kMs, qPrintable(QString::number(movie->duration)));
        const QImage frame = firstFrame(output);
        QVERIFY(!frame.isNull());
        QVERIFY(qRed(frame.pixel(20, 20)) > 150 && qBlue(frame.pixel(20, 20)) < 100);
        QVERIFY(!Record::trim(source, output, 3 * Record::kSecond, Record::kSecond));
    }

    void helperRecordsStopsAndTrims() {
        const QString path = m_folder.filePath(QStringLiteral("helper.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        helper.send(start(path, true, false, 0));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("started")).isEmpty(), 15000);
        const QCborMap started = eventNamed(events, QStringLiteral("started"));
        QCOMPARE(started[QStringLiteral("width")].toInteger(), 640);
        QCOMPARE(started[QStringLiteral("height")].toInteger(), 360);
        QVERIFY(started[QStringLiteral("mic")].toBool());
        QTRY_VERIFY_WITH_TIMEOUT(recordedMs(events) >= 2000, 15000);

        helper.send(command(QStringLiteral("stop")));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty(), 15000);
        const QCborMap stopped = eventNamed(events, QStringLiteral("stopped"));
        QVERIFY(!stopped[QStringLiteral("cancelled")].toBool());
        QVERIFY(!stopped[QStringLiteral("limit")].toBool());
        QVERIFY(stopped[QStringLiteral("durationMs")].toInteger() >= 2000);
        QCOMPARE(stopped[QStringLiteral("bytes")].toInteger(), QFileInfo(path).size());
        const std::optional<Record::Movie> movie = Record::probe(path);
        QVERIFY(movie);
        QVERIFY(movie->aac);
        QVERIFY(movie->duration >= 1800 * kMs);

        const QString output = m_folder.filePath(QStringLiteral("helper-cut.mp4"));
        QCborMap request = command(QStringLiteral("trim"));
        request.insert(QStringLiteral("input"), path);
        request.insert(QStringLiteral("output"), output);
        request.insert(QStringLiteral("startMs"), 500);
        request.insert(QStringLiteral("endMs"), 1500);
        helper.send(request);
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("trimmed")).isEmpty(), 15000);
        QVERIFY(qAbs(eventNamed(events, QStringLiteral("trimmed"))[QStringLiteral("durationMs")].toInteger() - 1000) < 300);
    }

    void helperStopsAtTheTimeLimit() {
        const QString path = m_folder.filePath(QStringLiteral("limit.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        helper.send(start(path, false, false, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty(), 15000);
        const QCborMap stopped = eventNamed(events, QStringLiteral("stopped"));
        QVERIFY(stopped[QStringLiteral("limit")].toBool());
        QVERIFY(qAbs(stopped[QStringLiteral("durationMs")].toInteger() - 1000) < 400);
    }

    void stillScreenKeepsItsLength() {
        const QString path = m_folder.filePath(QStringLiteral("still.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        helper.send(start(path, false, true, 0));
        QTRY_VERIFY_WITH_TIMEOUT(recordedMs(events) >= 2500, 15000);
        helper.send(command(QStringLiteral("stop")));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty(), 15000);
        const std::optional<Record::Movie> movie = Record::probe(path);
        QVERIFY(movie);
        QVERIFY2(movie->duration >= 2300 * kMs, qPrintable(QString::number(movie->duration)));
    }

    void pausedTimeIsNotRecorded() {
        const QString path = m_folder.filePath(QStringLiteral("paused.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        helper.send(start(path, true, false, 0));
        QTRY_VERIFY_WITH_TIMEOUT(recordedMs(events) >= 500, 15000);
        const qint64 before = recordedMs(events);
        helper.send(command(QStringLiteral("pause")));
        QTest::qWait(1500);
        helper.send(command(QStringLiteral("resume")));
        helper.send(command(QStringLiteral("stop")));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty(), 15000);
        const qint64 kept = eventNamed(events, QStringLiteral("stopped"))[QStringLiteral("durationMs")].toInteger();
        QVERIFY2(kept < before + 1000, qPrintable(QString::number(kept)));
    }

    void cancelRemovesTheFile() {
        const QString path = m_folder.filePath(QStringLiteral("cancel.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        helper.send(start(path, false, false, 0));
        QTRY_VERIFY_WITH_TIMEOUT(recordedMs(events) >= 500, 15000);
        helper.send(command(QStringLiteral("cancel")));
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty(), 15000);
        QVERIFY(eventNamed(events, QStringLiteral("stopped"))[QStringLiteral("cancelled")].toBool());
        QVERIFY(!QFile::exists(path));
    }

    void closingThePipeFinishesTheFile() {
        const QString path = m_folder.filePath(QStringLiteral("orphan.mp4"));
        HelperProcess helper(QStringLiteral("record-synthetic"));
        QSignalSpy events(&helper, &HelperProcess::received);
        QSignalSpy finished(&helper, &HelperProcess::finished);
        helper.send(start(path, true, false, 0));
        QTRY_VERIFY_WITH_TIMEOUT(recordedMs(events) >= 1000, 15000);
        helper.closeInput();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
        const std::optional<Record::Movie> movie = Record::probe(path);
        QVERIFY(movie);
        QVERIFY(movie->duration >= 800 * kMs);
    }

    void capturesItsOwnWindow() {
        const HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        if (desktop) CloseDesktop(desktop);
        if (!desktop || QGuiApplication::screens().isEmpty()) QSKIP("no desktop in this session");
        class Green : public QRasterWindow {
            void paintEvent(QPaintEvent*) override {
                QPainter painter(this);
                painter.fillRect(QRect(QPoint(0, 0), size()), Qt::green);
            }
        } window;
        window.setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        window.resize(240, 160);
        window.show();
        if (!QTest::qWaitForWindowExposed(&window)) QSKIP("no desktop in this session");

        const QString path = m_folder.filePath(QStringLiteral("window.mp4"));
        HelperProcess helper(QStringLiteral("record"));
        QSignalSpy events(&helper, &HelperProcess::received);
        QCborMap request = command(QStringLiteral("start"));
        request.insert(QStringLiteral("window"), static_cast<qint64>(window.winId()));
        request.insert(QStringLiteral("output"), path);
        request.insert(QStringLiteral("maxSeconds"), 1);
        helper.send(request);
        QTRY_VERIFY_WITH_TIMEOUT(!eventNamed(events, QStringLiteral("stopped")).isEmpty()
                                     || !eventNamed(events, QStringLiteral("error")).isEmpty(),
                                 20000);
        const QString code = eventNamed(events, QStringLiteral("error"))[QStringLiteral("code")].toString();
        if (code == QLatin1String("source")) QSKIP("window capture is not available in this session");
        QVERIFY2(code.isEmpty(), qPrintable(code));
        const QImage frame = firstFrame(path);
        QVERIFY(!frame.isNull());
        const QColor centre = frame.pixelColor(frame.width() / 3, frame.height() / 3);
        QVERIFY2(centre.green() > 150 && centre.red() < 100 && centre.blue() < 100, qPrintable(centre.name()));
    }

private:
    static QCborMap start(const QString& path, bool sound, bool still, int maxSeconds) {
        QCborMap request = command(QStringLiteral("start"));
        request.insert(QStringLiteral("w"), 641);
        request.insert(QStringLiteral("h"), 361);
        request.insert(QStringLiteral("mic"), sound);
        request.insert(QStringLiteral("still"), still);
        request.insert(QStringLiteral("output"), path);
        request.insert(QStringLiteral("maxSeconds"), maxSeconds);
        return request;
    }

    QTemporaryDir m_folder;
};

int main(int argc, char* argv[]) {
    if (Zalos::Core::isHelperRun(argc, argv)) {
        if (std::string_view(argv[2]) != "record-synthetic") return Zalos::Core::helperMain(argc, argv);
        HelperChannel channel;
        return Record::serve(channel, syntheticDevices());
    }
    qputenv("QT_QPA_PLATFORM", "windows");
    QGuiApplication app(argc, argv);
    TestScreenRecorder test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_screen_recorder.moc"
