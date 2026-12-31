#include "test_system_chat_support.h"
#include "core/network/chat_window.h"
#include "core/platform/app_lock.h"
#include "core/platform/desktop_notifications.h"
#include "core/platform/ui_state.h"

using Zalos::Core::Network::ChatWindow;
using Zalos::Core::Network::ChatWindows;

class TestSystemChatWindow : public QObject {
    Q_OBJECT

    using Request = TestSupport::LoopbackApi::Request;

    static QJsonObject paramsOf(const Request& request) {
        const QUrl url(QStringLiteral("http://x") + request.target);
        QString encoded = QUrlQuery(url.query(QUrl::FullyEncoded)).queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded);
        if (encoded.isEmpty()) {
            const QUrlQuery body(QString::fromUtf8(request.body));
            encoded = body.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded);
        }
        const QString key = QString::fromLatin1(QByteArray(32, 'A').toBase64());
        return QJsonDocument::fromJson(ZaloCrypto::decodeAES(key, QUrl::fromPercentEncoding(encoded.toUtf8()))).object();
    }

    static QStringList recipients(const QList<Request>& seen, const QString& path) {
        QStringList out;
        for (const Request& request : seen) {
            if (!request.target.contains(path)) continue;
            const QJsonObject params = paramsOf(request);
            const QString key = params.contains(QStringLiteral("grid")) ? QStringLiteral("grid") : QStringLiteral("toid");
            out << params.value(key).toVariant().toString();
        }
        return out;
    }

    static void signIn(ZaloClient& client, TestSupport::LoopbackApi& api) {
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.apiClient()->session()->setLoginInfoForTesting(api.loginInfo(QStringLiteral("u-me")));
        client.setUserForTesting(QStringLiteral("u-anh"), QStringLiteral("Fixture Anh"), QString());
        client.setUserForTesting(QStringLiteral("u-binh"), QStringLiteral("Fixture Bình"), QString());
        client.setUserForTesting(QStringLiteral("u-main"), QStringLiteral("Fixture Main"), QString());
    }

    static void hear(ZaloClient& client, const QString& peer, const QString& id, const QString& text) {
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", id}, {"cliMsgId", id}, {"uidFrom", peer}, {"idTo", "0"}, {"msgType", "webchat"},
            {"content", text}, {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, false, false);
    }

    static void own(ZaloClient& client, const QString& peer, const QString& id, const QString& text) {
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", id}, {"cliMsgId", id}, {"uidFrom", "0"}, {"idTo", peer}, {"msgType", "webchat"},
            {"content", text}, {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, false, false);
    }

    static void compareThreads(const MessageModel& window, const MessageModel& main, const QString& conv) {
        const QVector<MessageItem>& mirrored = window.threadOf(conv);
        const QVector<MessageItem>& kept = main.threadOf(conv);
        QCOMPARE(mirrored.size(), kept.size());
        QCOMPARE(window.rowCount(), int(kept.size()));
        for (qsizetype i = 0; i < kept.size(); ++i) {
            QCOMPARE(mirrored.at(i).id, kept.at(i).id);
            QCOMPARE(mirrored.at(i).text, kept.at(i).text);
            QCOMPARE(mirrored.at(i).reaction, kept.at(i).reaction);
            QCOMPARE(mirrored.at(i).status, kept.at(i).status);
            QCOMPARE(mirrored.at(i).isRecalled, kept.at(i).isRecalled);
        }
    }

    static void openEngine(QQmlApplicationEngine& engine, QQuickWindow*& window) {
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Zalos::Core::Platform::IconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1100, 720);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        TestSupport::waitForUiSettled(window, 200);
    }

    static QQuickWindow* popOf(ZaloClient& client, const QString& conv) {
        ChatWindow* chat = client.chatWindows()->find(conv);
        return chat ? chat->surface() : nullptr;
    }

    static void activate(QWindow* window) {
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
    }

private slots:
    void initTestCase() { systemTestSetup(); }
    void init() { systemTestPerTest(); }
    void cleanupTestCase() { systemTestTeardown(); }

    void testOneWindowPerConversation() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        signIn(client, api);
        hear(client, "u-anh", "7001", "xin chào");
        client.selectConversation("u-main", "Fixture Main", "");
        ChatWindows* windows = client.chatWindows();

        QVERIFY(windows->canOpen("u-anh"));
        QVERIFY(!windows->canOpen("u-nobody"));
        QVERIFY(!windows->canOpen(""));
        windows->open("u-anh");
        QCOMPARE(windows->count(), 1);
        ChatWindow* anh = windows->find("u-anh");
        QVERIFY(anh != nullptr);
        QCOMPARE(anh->name(), QString("Fixture Anh"));
        QSignalSpy raised(anh, &ChatWindow::raiseRequested);
        windows->open("u-anh");
        QCOMPARE(windows->count(), 1);
        QCOMPARE(raised.count(), 1);
        QCOMPARE(client.currentConversationId(), QString("u-main"));
    }

    void testWindowFollowsTheMainModel() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        signIn(client, api);
        hear(client, "u-anh", "7101", "tin đầu");
        own(client, "u-anh", "7102", "tin của tôi");
        client.selectConversation("u-main", "Fixture Main", "");
        client.chatWindows()->open("u-anh");
        ChatWindow* anh = client.chatWindows()->find("u-anh");
        MessageModel* main = client.messageModel();
        QTRY_COMPARE(anh->messageModel()->rowCount(), 2);
        compareThreads(*anh->messageModel(), *main, "u-anh");

        hear(client, "u-anh", "7103", "tin mới tới");
        QTRY_COMPARE(anh->messageModel()->rowCount(), 3);
        compareThreads(*anh->messageModel(), *main, "u-anh");
        QCOMPARE(main->rowCount(), main->threadSize("u-main"));

        main->setReaction("u-anh", "7101", "❤️ 1");
        compareThreads(*anh->messageModel(), *main, "u-anh");
        main->markRecalled("u-anh", "7101", "đã thu hồi");
        QVERIFY(anh->messageModel()->message("u-anh", "7101").isRecalled);
        compareThreads(*anh->messageModel(), *main, "u-anh");
        main->removeMessage("u-anh", "7102");
        compareThreads(*anh->messageModel(), *main, "u-anh");

        MessageItem local;
        local.id = "local-1";
        local.cliMsgId = "local-1";
        local.isMine = true;
        local.text = "đang gửi";
        local.status = "sending";
        local.ts = QDateTime::currentMSecsSinceEpoch() + 1000;
        main->mergeMessages("u-anh", {local});
        main->confirmMessage("u-anh", "local-1", "7104");
        QVERIFY(anh->messageModel()->contains("u-anh", "7104"));
        compareThreads(*anh->messageModel(), *main, "u-anh");
    }

    void testActionsFromWindowsGoToTheirOwnConversation() {
        QList<Request> seen;
        int serial = 8800;
        TestSupport::LoopbackApi api([&](const Request& request) {
            seen.append(request);
            return TestSupport::jsonEnvelope(0, QJsonObject{{"msgId", ++serial}});
        });
        ZaloClient client;
        signIn(client, api);
        hear(client, "u-main", "7200", "tin của cửa sổ chính");
        hear(client, "u-anh", "7201", "tin của Anh");
        hear(client, "u-binh", "7202", "tin của Bình");
        own(client, "u-binh", "7203", "tin tôi gửi Bình");
        client.selectConversation("u-main", "Fixture Main", "");
        client.setReplyTarget("7200");
        QCOMPARE(client.replyTarget().value("id").toString(), QString("7200"));

        ChatWindows* windows = client.chatWindows();
        windows->open("u-anh");
        windows->open("u-binh");
        ChatWindow* anh = windows->find("u-anh");
        ChatWindow* binh = windows->find("u-binh");
        QTRY_VERIFY(anh->messageModel()->contains("u-anh", "7201"));
        QTRY_VERIFY(binh->messageModel()->contains("u-binh", "7203"));
        seen.clear();

        QVERIFY(binh->send("lời nhắn cho Bình", {}, {}));
        anh->setReply("7201");
        QCOMPARE(anh->replyTarget().value("id").toString(), QString("7201"));
        QVERIFY(binh->replyTarget().isEmpty());
        QVERIFY(anh->send("trả lời Anh", {}, {}));
        QVERIFY(anh->replyTarget().isEmpty());
        QCOMPARE(client.replyTarget().value("id").toString(), QString("7200"));
        QTRY_COMPARE(recipients(seen, "/api/message/sms"), QStringList{"u-binh"});
        QTRY_COMPARE(recipients(seen, "/api/message/quote"), QStringList{"u-anh"});

        binh->sendStickerItem(101, 202, 1);
        QTRY_COMPARE(recipients(seen, "/api/message/sticker"), QStringList{"u-binh"});

        anh->react("7201", "heart");
        QTRY_COMPARE(recipients(seen, "/api/message/reaction"), QStringList{"u-anh"});

        binh->react("7201", "heart");
        anh->recall("7203");
        anh->deleteForMe("7202");
        QCOMPARE(recipients(seen, "/api/message/reaction"), QStringList{"u-anh"});
        QVERIFY(client.pendingRecallMessage().isEmpty());
        QVERIFY(client.messageModel()->contains("u-binh", "7202"));

        binh->recall("7203");
        QCOMPARE(client.pendingRecallConversation(), QString("u-binh"));
        client.setReplyTarget("7200");
        QTRY_COMPARE_WITH_TIMEOUT(recipients(seen, "/api/message/undo"), QStringList{"u-binh"}, 8000);

        QTemporaryFile file(QDir::tempPath() + "/nola_pop_XXXXXX.txt");
        QVERIFY(file.open());
        file.write("fixture");
        file.close();
        QVERIFY(anh->send("", {}, {QUrl::fromLocalFile(file.fileName()).toString()}));
        QTRY_COMPARE_WITH_TIMEOUT(recipients(seen, "/api/message/asyncfile/upload").value(0), QString("u-anh"), 8000);

        for (const Request& request : std::as_const(seen)) {
            const QJsonObject params = paramsOf(request);
            const QString to = params.value("toid").toVariant().toString();
            if (request.target.contains("/api/message/")) QVERIFY2(to != "u-main", qPrintable(request.target));
        }
        QCOMPARE(client.currentConversationId(), QString("u-main"));
    }

    void testReadOnlyWhileTheWindowIsActive() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        signIn(client, api);
        hear(client, "u-anh", "7301", "tin một");
        client.selectConversation("u-main", "Fixture Main", "");
        client.chatWindows()->open("u-anh");
        ChatWindow* anh = client.chatWindows()->find("u-anh");
        QTRY_VERIFY(!client.isCacheMergePendingForTesting("u-anh"));
        ConversationModel* conversations = client.conversationModel();
        auto* notifications = client.notificationsForTesting();
        const int shownBefore = notifications->shownForTesting("thread:u-anh");

        hear(client, "u-anh", "7302", "tin hai");
        QVERIFY(conversations->conversation("u-anh").unreadCount > 0);
        QTRY_VERIFY(notifications->shownForTesting("thread:u-anh") > shownBefore);

        QQuickWindow surface;
        surface.resize(320, 400);
        anh->attach(&surface);
        surface.show();
        QVERIFY(QTest::qWaitForWindowExposed(&surface));
        activate(&surface);
        QTRY_COMPARE(conversations->conversation("u-anh").unreadCount, 0);

        const int shownActive = notifications->shownForTesting("thread:u-anh");
        hear(client, "u-anh", "7303", "tin ba");
        QCOMPARE(conversations->conversation("u-anh").unreadCount, 0);
        QTest::qWait(100);
        QCOMPARE(notifications->shownForTesting("thread:u-anh"), shownActive);

        anh->setAtEnd(false);
        hear(client, "u-anh", "7304", "tin bốn");
        QCOMPARE(conversations->conversation("u-anh").unreadCount, 1);
        anh->setAtEnd(true);
        QCOMPARE(conversations->conversation("u-anh").unreadCount, 0);
    }

    void testDraftIsKeptAndHiddenOrSignedOutWindowsClose() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        signIn(client, api);
        hear(client, "u-anh", "7401", "tin của Anh");
        hear(client, "u-binh", "7402", "tin của Bình");
        client.selectConversation("u-main", "Fixture Main", "");
        ChatWindows* windows = client.chatWindows();

        windows->open("u-anh");
        windows->find("u-anh")->setDraftText("đang viết dở");
        windows->close("u-anh");
        QCOMPARE(windows->count(), 0);
        QCOMPARE(client.draftFor("u-anh"), QString("đang viết dở"));
        windows->open("u-anh");
        QCOMPARE(windows->find("u-anh")->draftText(), QString("đang viết dở"));

        windows->open("u-binh");
        QCOMPARE(windows->count(), 2);
        client.setHiddenThreadsForTesting({"u-binh"});
        QCOMPARE(windows->count(), 1);
        QVERIFY(!windows->canOpen("u-binh"));
        QVERIFY(windows->find("u-anh") != nullptr);
        client.setHiddenThreadsForTesting({});

        client.logout(false);
        QCOMPARE(windows->count(), 0);
    }

    void testWindowUiSendsAndFollowsTheAppState() {
        QList<Request> seen;
        int serial = 9900;
        TestSupport::LoopbackApi api([&](const Request& request) {
            seen.append(request);
            return TestSupport::jsonEnvelope(0, QJsonObject{{"msgId", ++serial}});
        });
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        if (client.appLock()->hasPasscode()) QSKIP("a code from another run is set in this profile");
        signIn(client, api);
        hear(client, "u-anh", "7501", "tin của Anh");
        hear(client, "u-anh", "7502", "Chuyển vào Vietcombank 0123456789012 NGUYEN VAN A");
        hear(client, "u-main", "7500", "tin của cửa sổ chính");
        selectConversationSettled(client, "u-main", "Fixture Main", "");
        QQmlApplicationEngine engine;
        QQuickWindow* main = nullptr;
        openEngine(engine, main);
        client.setReplyTarget("7500");

        client.chatWindows()->open("u-anh");
        QTRY_VERIFY(popOf(client, "u-anh") != nullptr);
        QQuickWindow* pop = popOf(client, "u-anh");
        QVERIFY(QTest::qWaitForWindowExposed(pop));
        activate(pop);
        TestSupport::waitForUiSettled(pop, 200);
        QCOMPARE(pop->title(), QString("Fixture Anh"));
        QVERIFY(findVisible(pop->contentItem(), "messageRow") != nullptr);

        QQuickItem* input = findVisible(pop->contentItem(), "popMsgInput");
        QVERIFY(input != nullptr);
        input->forceActiveFocus();
        input->setProperty("text", "gõ từ cửa sổ riêng");
        seen.clear();
        QTest::keyClick(pop, Qt::Key_Return);
        QTRY_COMPARE(recipients(seen, "/api/message/sms"), QStringList{"u-anh"});
        QCOMPARE(input->property("text").toString(), QString());
        QCOMPARE(client.replyTarget().value("id").toString(), QString("7500"));

        QQuickItem* like = nullptr;
        QTRY_VERIFY((like = findVisible(pop->contentItem(), "quickLikeArea")) != nullptr);
        const QPoint likeAt = like->mapToScene(QPointF(like->width() / 2, like->height() / 2)).toPoint();
        seen.clear();
        QTest::mouseClick(pop, Qt::RightButton, Qt::NoModifier, likeAt);
        QTest::qWait(100);
        QCOMPARE(recipients(seen, "/api/message/sms"), QStringList());
        QTest::mouseClick(pop, Qt::LeftButton, Qt::NoModifier, likeAt);
        QTRY_COMPARE(recipients(seen, "/api/message/sms"), QStringList{"u-anh"});

        QList<QQuickItem*> rows;
        findVisual(pop->contentItem(), "messageRow", rows);
        QQuickItem* heard = nullptr;
        for (QQuickItem* row : std::as_const(rows)) {
            if (row->property("msgId").toString() == "7501") heard = row;
        }
        QVERIFY(heard != nullptr);
        const QVariantMap menuMessage{{"id", "7501"}, {"text", "tin của Anh"}, {"isMine", false},
                                      {"messageType", "text"}, {"url", ""}};
        QVERIFY(QMetaObject::invokeMethod(heard, "openMessageMenuRequested", Q_ARG(QQuickItem*, heard),
                                          Q_ARG(QVariant, menuMessage), Q_ARG(double, 40.0), Q_ARG(double, 10.0)));
        QTRY_VERIFY(findVisible(pop->contentItem(), "menuReplyRow") != nullptr);
        QVERIFY(findVisible(pop->contentItem(), "selectMessagesRow") == nullptr);
        QQuickItem* replyRow = findVisible(pop->contentItem(), "menuReplyRow");
        QVERIFY(QMetaObject::invokeMethod(replyRow, "triggered"));
        QCOMPARE(client.chatWindows()->find("u-anh")->replyTarget().value("id").toString(), QString("7501"));
        QCOMPARE(client.replyTarget().value("id").toString(), QString("7500"));

        const QVariantMap bankMessage{{"id", "7502"}, {"text", "Chuyển vào Vietcombank 0123456789012 NGUYEN VAN A"},
                                      {"isMine", false}, {"messageType", "text"}, {"url", ""}};
        QTRY_VERIFY(findVisible(pop->contentItem(), "menuReplyRow") == nullptr);
        QVERIFY(QMetaObject::invokeMethod(heard, "openMessageMenuRequested", Q_ARG(QQuickItem*, heard),
                                          Q_ARG(QVariant, bankMessage), Q_ARG(double, 40.0), Q_ARG(double, 10.0)));
        QTRY_VERIFY(findVisible(pop->contentItem(), "menuSaveBankRow") != nullptr);
        QVERIFY(QMetaObject::invokeMethod(findVisible(pop->contentItem(), "menuSaveBankRow"), "triggered"));
        QTRY_VERIFY(client.ui()->showBankAccountsModal());
        QCOMPARE(client.currentConversationId(), QString("u-anh"));
        client.ui()->closeBankAccounts();
        selectConversationSettled(client, "u-main", "Fixture Main", "");
        client.setReplyTarget("7500");

        const auto clearPasscode = qScopeGuard([&]() {
            if (client.appLock()->locked()) client.appLock()->unlock("2468");
            client.appLock()->removePasscode("2468");
        });
        QVERIFY(client.appLock()->setPasscode("", "2468"));
        client.appLock()->lock();
        QTRY_VERIFY(!pop->isVisible());
        QVERIFY(!client.chatWindows()->canOpen("u-main"));
        QVERIFY(client.appLock()->unlock("2468"));
        QTRY_VERIFY(pop->isVisible());

        main->hide();
        QVERIFY(pop->isVisible());
        QSignalSpy lastClosed(qGuiApp, &QGuiApplication::lastWindowClosed);
        pop->close();
        QTRY_COMPARE(client.chatWindows()->count(), 0);
        QCOMPARE(lastClosed.count(), 0);
    }

    void testClosingTheMainWindowWithoutTrayClosesPopOuts() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setTrayAvailableForTesting(0);
        signIn(client, api);
        hear(client, "u-anh", "7601", "tin của Anh");
        selectConversationSettled(client, "u-main", "Fixture Main", "");
        QQmlApplicationEngine engine;
        QQuickWindow* main = nullptr;
        openEngine(engine, main);
        client.chatWindows()->open("u-anh");
        QTRY_VERIFY(popOf(client, "u-anh") != nullptr);
        main->close();
        QTRY_COMPARE(client.chatWindows()->count(), 0);
    }

    void testWindowScreenshots() {
        TestSupport::LoopbackApi api([](const Request&) { return TestSupport::jsonEnvelope(1); });
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        const int savedMode = themeMgr.themeMode();
        const auto restoreTheme = qScopeGuard([&]() { themeMgr.setThemeMode(savedMode); });
        signIn(client, api);
        client.setGroupForTesting("g-design", "Nhóm thiết kế sản phẩm", QString());
        client.setOnlineIdsForTesting({"u-anh"});
        hear(client, "u-anh", "7701", "Chiều nay họp lúc 3 giờ nhé");
        selectConversationSettled(client, "u-main", "Fixture Main", "");

        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 600000;
        const auto item = [base](const QString& id, bool mine, const QString& text, int minute) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = id;
            m.isMine = mine;
            m.senderId = mine ? QStringLiteral("u-me") : QStringLiteral("u-anh");
            m.senderName = mine ? QString() : QStringLiteral("Fixture Anh");
            m.status = mine ? QStringLiteral("sent") : QString();
            m.text = text;
            m.ts = base + minute * 60000;
            m.timeStr = QDateTime::fromMSecsSinceEpoch(m.ts).toString(QStringLiteral("HH:mm"));
            return m;
        };
        QVector<MessageItem> items{
            item("7702", false, "Mình gửi bản thiết kế mới rồi, mọi người xem giúp phần màu nền với khoảng cách giữa các nút", 1),
            item("7703", true, "Đẹp đó, để mình xem kỹ tối nay", 2),
            item("7704", false, "Ok 👍", 3),
            item("7705", true, "Phần tiêu đề hơi to, mình nghĩ giảm một cỡ", 4),
            item("7706", false, "Để mình chỉnh", 5)};
        items[3].quoteMsgId = "7702";
        items[3].quoteSender = "Fixture Anh";
        items[3].quoteText = "Mình gửi bản thiết kế mới rồi";
        items[4].reaction = "❤️ 2";
        client.messageModel()->mergeMessages("u-anh", items);

        QQmlApplicationEngine engine;
        QQuickWindow* main = nullptr;
        openEngine(engine, main);
        client.chatWindows()->open("u-anh");
        QTRY_VERIFY(popOf(client, "u-anh") != nullptr);
        QQuickWindow* pop = popOf(client, "u-anh");
        QVERIFY(QTest::qWaitForWindowExposed(pop));
        pop->resize(420, 640);
        activate(pop);
        themeMgr.setThemeMode(ThemeManager::ZaloLight);
        TestSupport::waitForUiSettled(pop, 500);
        QVERIFY(pop->grabWindow().save(QStringLiteral(ZALOS_BUILD_DIR "/ui_popout_light.png")));
        themeMgr.setThemeMode(ThemeManager::ZaloDark);
        client.chatWindows()->find("u-anh")->setReply("7701");
        QVERIFY(!client.chatWindows()->find("u-anh")->replyTarget().isEmpty());
        TestSupport::waitForUiSettled(pop, 500);
        QVERIFY(pop->grabWindow().save(QStringLiteral(ZALOS_BUILD_DIR "/ui_popout_dark.png")));
        themeMgr.setThemeMode(ThemeManager::ZaloLight);
        pop->resize(340, 420);
        TestSupport::waitForUiSettled(pop, 500);
        QQuickItem* list = pop->findChild<QQuickItem*>("popMessageList");
        QVERIFY(list);
        QTRY_VERIFY(list->property("distanceToEnd").toReal() < 2);
        QVERIFY(pop->grabWindow().save(QStringLiteral(ZALOS_BUILD_DIR "/ui_popout_small.png")));

        QImage picture(900, 1200, QImage::Format_RGB32);
        picture.fill(QColor(0x2f, 0x6f, 0x8f));
        const QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("anh.png"));
        QVERIFY(picture.save(path));
        const QString url = QUrl::fromLocalFile(path).toString();
        const QVariantList shown{QVariantMap{{"msgId", "7704"}, {"url", url}, {"thumb", url}, {"senderName", "Fixture Anh"}, {"ts", base}}};
        auto* state = engine.singletonInstance<QObject*>(QStringLiteral("Zalos"), QStringLiteral("ImageViewerState"));
        QVERIFY(state);
        pop->resize(420, 640);
        QVERIFY(QMetaObject::invokeMethod(state, "showIn", Q_ARG(QString, "u-anh"), Q_ARG(QString, "Fixture Anh"),
                                          Q_ARG(QVariant, QVariant(shown)), Q_ARG(int, 0)));
        QQuickItem* viewer = nullptr;
        QTRY_VERIFY((viewer = findVisible(pop->contentItem(), "imageViewerRoot")) != nullptr);
        QVERIFY(findVisible(main->contentItem(), "imageViewerRoot") == nullptr);
        TestSupport::waitForUiSettled(pop, 500);
        QVERIFY(pop->grabWindow().save(QStringLiteral(ZALOS_BUILD_DIR "/ui_popout_viewer.png")));
        const QWindow::Visibility mainBefore = main->visibility();
        QVERIFY(QMetaObject::invokeMethod(viewer, "toggleFullScreen"));
        QTRY_COMPARE(pop->visibility(), QWindow::FullScreen);
        QCOMPARE(main->visibility(), mainBefore);
        QVERIFY(QMetaObject::invokeMethod(viewer, "toggleFullScreen"));
        QTRY_COMPARE(pop->visibility(), QWindow::Windowed);
        QVERIFY(QMetaObject::invokeMethod(state, "close"));
        client.chatWindows()->closeAll();
    }
};

int runChatWindowTests(int argc, char** argv) { return runSuite<TestSystemChatWindow>(argc, argv); }

#include "test_system_chat_window.moc"
