#include "network/chat_window.h"

#include "models/conversation_model.h"
#include "network/hidden_chats.h"
#include "network/sticker_store.h"
#include "network/zalo_client.h"
#include "platform/app_lock.h"
#include "platform/app_settings.h"
#include "views/chat_controller_views.h"

#include <QCoreApplication>
#include <QEvent>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace Zalos::Core::Network {

namespace {

constexpr auto kWidthKey = "window/chatWidth";
constexpr auto kHeightKey = "window/chatHeight";

}

ChatWindow::ChatWindow(ZaloClient* client, ChatWindows* windows, const QString& convId, int slot)
    : QObject(windows), m_client(client), m_windows(windows), m_convId(convId),
      m_model(new Models::MessageModel(this)), m_composer(new Models::RichComposer(this)), m_slot(slot) {
    if (convId == client->m_currentConvId) {
        m_openedName = client->m_currentConvName;
        m_openedAvatar = client->m_currentConvAvatar;
    }
    client->m_messageModel->addMirror(m_model, convId);
    connect(m_model, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex&, int first, int last) {
        m_client->queueUnknownSenders(m_convId, first, last);
    });
    connect(m_model, &QAbstractItemModel::modelReset, this, [this]() {
        m_client->queueUnknownSenders(m_convId, 0, m_model->rowCount() - 1);
    });
    connect(m_model, &QAbstractItemModel::dataChanged, this, &ChatWindow::revalidateReply);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &ChatWindow::revalidateReply);
    connect(m_composer, &Models::RichComposer::limitExceeded, client, &ZaloClient::noticeTextTooLong);
    connect(client->m_appLock, &Platform::AppLock::lockedChanged, this, &ChatWindow::updateViewing);
    m_composer->setCtrlEnterSends(client->m_sendKey == QLatin1String("ctrlEnter"));
    m_initialDraft = client->draftFor(convId);
    m_draft = m_initialDraft;
}

void ChatWindow::load() {
    m_client->touchResidentThread(m_convId);
    for (const Models::MessageItem& item : m_model->threadOf(m_convId)) {
        if (!m_client->m_messageThread.contains(item.id)) m_client->m_messageThread.insert(item.id, m_convId);
    }
    m_client->queueUnknownSenders(m_convId, 0, m_model->rowCount() - 1);
    if (isGroup()) m_client->groupMembers(m_convId);
    else fetchPresence();
    QPointer<ChatWindow> self(this);
    const int unread = m_client->m_conversationModel->conversation(m_convId).unreadCount;
    m_client->mergeCachedThreadAsync(m_convId, [self, unread]() {
        if (!self) return;
        self->m_model->setUnreadMarker(self->m_convId, unread);
        self->m_client->fetchInitialConversationHistory(self->m_convId);
        if (self->viewing()) self->m_client->markConversationRead(self->m_convId);
    });
}

void ChatWindow::fetchPresence() {
    if (!m_client->m_isLoggedIn || isGroup() || isCloud() || online()) return;
    QPointer<ChatWindow> self(this);
    m_client->fetchLastOnlineOf(m_convId, [self](qint64 lastOnline) {
        if (self) self->setLastOnline(lastOnline);
    });
}

void ChatWindow::setLastOnline(qint64 lastOnline) {
    if (m_lastOnline == lastOnline) return;
    m_lastOnline = lastOnline;
    refresh();
}

int ChatWindow::savedWidth() const {
    return Platform::AppSettings::readInt(QLatin1String(kWidthKey));
}

int ChatWindow::savedHeight() const {
    return Platform::AppSettings::readInt(QLatin1String(kHeightKey));
}

QString ChatWindow::name() const {
    const QString listed = m_client->m_conversationModel->conversation(m_convId).name;
    if (!listed.isEmpty()) return listed;
    if (!m_openedName.isEmpty()) return m_openedName;
    const QString known = isGroup() ? m_client->m_groups.value(m_convId).name : m_client->m_users.value(m_convId).name;
    return known.isEmpty() ? m_client->L("Người dùng Zalo", "Zalo user") : known;
}

QString ChatWindow::avatar() const {
    const QString listed = m_client->m_conversationModel->conversation(m_convId).avatarUrl;
    if (!listed.isEmpty()) return listed;
    if (!m_openedAvatar.isEmpty()) return m_openedAvatar;
    return isGroup() ? m_client->m_groups.value(m_convId).avatar : m_client->m_users.value(m_convId).avatar;
}

bool ChatWindow::isGroup() const {
    return m_client->isGroupThread(m_convId);
}

bool ChatWindow::isCloud() const {
    return m_client->isCloudThread(m_convId, m_client->m_conversationModel->conversation(m_convId).name);
}

bool ChatWindow::isOfficial() const {
    return m_client->isOfficialOrSystemAccount(m_convId, name());
}

int ChatWindow::memberCount() const {
    return m_client->m_groups.value(m_convId).memberCount;
}

bool ChatWindow::online() const {
    return !isGroup() && !isCloud() && !isOfficial() && m_client->m_onlineIds.contains(m_convId);
}

bool ChatWindow::typing() const {
    return !isCloud() && m_client->m_typingUntil.contains(m_convId);
}

QString ChatWindow::status() const {
    if (isCloud()) return {};
    return m_client->statusTextOf(m_convId, isGroup(), isOfficial(), m_lastOnline);
}

QString ChatWindow::subtitle() const {
    if (isCloud()) return {};
    if (isGroup()) {
        const int members = memberCount();
        return members > 0 ? QString::number(members) + m_client->L(" thành viên", " members") : m_client->L("Nhóm", "Group");
    }
    return online() ? m_client->L("Đang hoạt động", "Active now") : status();
}

bool ChatWindow::blocked() const {
    return !isGroup() && m_client->m_blockedIds.contains(m_convId);
}

QString ChatWindow::lockReason() const {
    return m_client->composerLockReasonFor(m_convId);
}

bool ChatWindow::historyExhausted() const {
    return m_client->m_historyExhausted.contains(m_convId);
}

void ChatWindow::setDraftText(const QString& text) {
    if (m_draft == text) return;
    m_draft = text;
    emit draftTextChanged();
}

void ChatWindow::persistDraft() {
    if (m_draft == m_initialDraft) return;
    m_client->storeDraft(m_convId, m_draft, *m_composer);
    m_initialDraft = m_draft;
}

void ChatWindow::restoreMentions() {
    m_composer->setMentions(m_client->draftMentions(m_convId));
}

bool ChatWindow::active() const {
    return m_window && m_window->isVisible() && !(m_window->windowStates() & Qt::WindowMinimized) && m_window->isActive();
}

bool ChatWindow::viewing() const {
    return m_atEnd && active() && !m_client->m_appLock->locked();
}

void ChatWindow::updateViewing() {
    const bool now = viewing();
    if (std::exchange(m_viewing, now) == now || !now) return;
    m_client->markConversationRead(m_convId);
}

void ChatWindow::setAtEnd(bool atEnd) {
    m_atEnd = atEnd;
    updateViewing();
}

void ChatWindow::setLoading(bool loading) {
    if (m_loading == loading) return;
    m_loading = loading;
    emit loadingHistoryChanged();
}

void ChatWindow::refresh() {
    emit infoChanged();
}

void ChatWindow::hide() {
    if (m_window) m_window->setVisible(false);
}

void ChatWindow::attach(QQuickWindow* window) {
    if (!window || m_window == window) return;
    m_window = window;
    window->installEventFilter(m_windows);
    const auto changed = [this]() {
        updateViewing();
        m_windows->noteState();
    };
    connect(window, &QWindow::activeChanged, this, changed);
    connect(window, &QWindow::visibilityChanged, this, changed);
    emit m_windows->windowAttached(window);
    changed();
}

void ChatWindow::saveSize(int width, int height) {
    Platform::AppSettings::writeInt(QLatin1String(kWidthKey), width);
    Platform::AppSettings::writeInt(QLatin1String(kHeightKey), height);
}

void ChatWindow::close() {
    m_windows->close(m_convId);
}

bool ChatWindow::owns(const QString& msgId) const {
    return m_model->contains(m_convId, msgId);
}

bool ChatWindow::send(const QString& text, const QVariantList& mentions, const QStringList& attachmentUrls) {
    QVariantMap reply = m_replyTarget;
    if (!m_client->m_chatController->submit(m_convId, *m_composer, text, mentions, attachmentUrls, &reply)) return false;
    if (reply.isEmpty()) clearReply();
    if (!m_initialDraft.isEmpty() && m_client->draftFor(m_convId) == m_initialDraft) m_client->setDraft(m_convId, QString());
    m_initialDraft.clear();
    m_model->clearUnreadMarker();
    return true;
}

void ChatWindow::sendQuick(const QString& text, const QVariantList& mentions) {
    QVariantMap reply = m_replyTarget;
    if (m_client->sendComposedTo(m_convId, text, mentions, {}, &reply) && reply.isEmpty()) clearReply();
}

void ChatWindow::sendSticker(const QVariantMap& sticker) {
    const qint64 id = sticker.value(QStringLiteral("id")).toLongLong();
    if (id <= 0) return;
    sendStickerItem(id, sticker.value(QStringLiteral("cateId")).toLongLong(), sticker.value(QStringLiteral("type")).toInt());
    m_client->m_stickerStore->keepRecent(sticker);
}

void ChatWindow::sendStickerItem(qint64 stickerId, qint64 cateId, int type) {
    m_client->sendStickerTo(m_convId, stickerId, cateId, type);
}

void ChatWindow::sendGif(const QString& url) {
    QPointer<ChatWindow> self(this);
    m_client->withGif(url, [self](const QString& path) {
        if (!self) return;
        self->m_client->sendFileToWithAlbum(self->m_convId, self->isGroup(), QUrl::fromLocalFile(path).toString(), {}, {});
    });
}

void ChatWindow::setReply(const QString& msgId) {
    const QVariantMap reply = m_client->replyPreview(m_convId, *m_model, msgId);
    if (reply == m_replyTarget) return;
    m_replyTarget = reply;
    emit replyTargetChanged();
}

void ChatWindow::clearReply() {
    if (m_replyTarget.isEmpty()) return;
    m_replyTarget.clear();
    emit replyTargetChanged();
}

void ChatWindow::revalidateReply() {
    if (!m_replyTarget.isEmpty()) setReply(m_replyTarget.value(QStringLiteral("id")).toString());
}

void ChatWindow::react(const QString& msgId, const QString& reactionKey) {
    if (owns(msgId)) m_client->reactIn(m_convId, msgId, reactionKey);
}

void ChatWindow::removeMyReaction(const QString& msgId) {
    if (owns(msgId)) m_client->removeReactionIn(m_convId, msgId);
}

void ChatWindow::recall(const QString& msgId) {
    if (owns(msgId)) m_client->recallIn(m_convId, msgId);
}

void ChatWindow::deleteForMe(const QString& msgId) {
    if (owns(msgId)) m_client->deleteForMeIn(m_convId, msgId);
}

void ChatWindow::deleteForEveryone(const QString& msgId) {
    if (owns(msgId)) m_client->deleteForEveryoneIn(m_convId, msgId);
}

void ChatWindow::resend(const QString& localId, const QString& text) {
    if (owns(localId)) m_client->resendFailedTextIn(m_convId, localId, text);
}

void ChatWindow::remind(const QString& msgId, const QString& preset) {
    if (owns(msgId)) m_client->remindMessageIn(m_convId, msgId, preset);
}

void ChatWindow::saveAlbum(const QString& msgId) {
    QVariantList items;
    for (const QString& url : m_model->albumUrls(msgId)) items.append(QVariantMap{{QStringLiteral("url"), url}});
    m_client->saveMediaBatch(items, name());
}

bool ChatWindow::canModerate() const {
    return m_client->canModerate(m_convId);
}

QVariantMap ChatWindow::menuInfoFor(const QString& msgId) const {
    return m_client->m_chatController->menuInfo(*m_model, msgId);
}

Views::ReactionDetailView* ChatWindow::reactionDetailView(const QString& msgId) {
    if (!m_reactionView) m_reactionView = new Views::ReactionDetailView(this);
    m_reactionView->apply(msgId.isEmpty() ? QVariantMap() : m_client->reactionDetails(msgId));
    return m_reactionView;
}

void ChatWindow::loadOlder() {
    m_client->loadOlderFor(m_convId);
}

void ChatWindow::notifyTyping() {
    m_client->sendTypingTo(m_convId, m_lastTypingSent);
}

bool ChatWindow::pasteClipboard() {
    QPointer<ChatWindow> self(this);
    return m_client->readClipboardFiles([self](const QVariantList& items) {
        if (!self) return false;
        emit self->attachmentsPasted(items);
        return true;
    });
}

void ChatWindow::undoSend(int batchId, QQuickTextDocument* document, Views::DraftAttachmentModel* attachments) {
    m_client->m_chatController->delay()->restore(batchId, document, attachments, this);
}

void ChatWindow::openInMain(const QString& msgId, const QString& convId) {
    const QString target = convId.isEmpty() ? m_convId : convId;
    if (msgId.isEmpty()) m_client->openConversationById(target);
    else m_client->openMessageFromSearch(target, msgId);
    raiseMain();
}

void ChatWindow::raiseMain() {
    emit m_client->windowActivationRequested(QString());
}

ChatWindows::ChatWindows(ZaloClient* client) : QAbstractListModel(client), m_client(client) {
    Models::ConversationModel* conversations = client->m_conversationModel;
    connect(conversations, &Models::ConversationModel::removed, this, &ChatWindows::discard);
    connect(conversations, &Models::ConversationModel::cleared, this, &ChatWindows::discardAll);
    connect(conversations, &QAbstractItemModel::dataChanged, this, &ChatWindows::refresh);
    connect(conversations, &QAbstractItemModel::modelReset, this, &ChatWindows::refresh);
    connect(client, &ZaloClient::conversationStatusChanged, this, &ChatWindows::refresh);
    connect(client, &ZaloClient::composerStateChanged, this, &ChatWindows::refresh);
    connect(client, &ZaloClient::blockedUsersChanged, this, &ChatWindows::refresh);
    connect(client, &ZaloClient::groupMembersChanged, this, &ChatWindows::refresh);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &ChatWindows::persistAll);
}

int ChatWindows::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant ChatWindows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_windows.size() || role != ChatWindowRole) return {};
    return QVariant::fromValue(m_windows.at(index.row()));
}

QHash<int, QByteArray> ChatWindows::roleNames() const {
    return {{ChatWindowRole, "chatWindow"}};
}

ChatWindow* ChatWindows::find(const QString& convId) const {
    for (ChatWindow* window : m_windows) {
        if (window->conversationId() == convId) return window;
    }
    return nullptr;
}

QStringList ChatWindows::ids() const {
    QStringList ids;
    for (const ChatWindow* window : m_windows) ids.append(window->conversationId());
    return ids;
}

bool ChatWindows::anyActive() const {
    return std::any_of(m_windows.cbegin(), m_windows.cend(), [](const ChatWindow* window) { return window->active(); });
}

bool ChatWindows::anyShown() const {
    return std::any_of(m_windows.cbegin(), m_windows.cend(), [](const ChatWindow* window) {
        const QQuickWindow* surface = window->surface();
        return surface && surface->isVisible() && !(surface->windowStates() & Qt::WindowMinimized);
    });
}

bool ChatWindows::isActive(const QString& convId) const {
    const ChatWindow* window = find(convId);
    return window && window->active();
}

bool ChatWindows::isViewing(const QString& convId) const {
    const ChatWindow* window = find(convId);
    return window && window->viewing();
}

bool ChatWindows::canOpen(const QString& convId) const {
    if (convId.isEmpty() || m_client->m_appLock->locked()) return false;
    if (m_client->m_hiddenChats && m_client->m_hiddenChats->contains(convId)) return false;
    return convId == m_client->m_currentConvId || m_client->m_conversationModel->contains(convId);
}

void ChatWindows::open(const QString& convId) {
    if (!canOpen(convId)) return;
    if (ChatWindow* existing = find(convId)) {
        emit existing->raiseRequested();
        return;
    }
    int slot = 1;
    while (std::any_of(m_windows.cbegin(), m_windows.cend(), [slot](const ChatWindow* w) { return w->slot() == slot; })) ++slot;
    auto* window = new ChatWindow(m_client, this, convId, slot);
    beginInsertRows({}, count(), count());
    m_windows.append(window);
    endInsertRows();
    emit countChanged();
    window->load();
}

void ChatWindows::close(const QString& convId) {
    ChatWindow* window = find(convId);
    if (!window) return;
    window->persistDraft();
    remove(window);
}

void ChatWindows::closeAll() {
    while (!m_windows.isEmpty()) close(m_windows.constLast()->conversationId());
}

void ChatWindows::discard(const QString& convId) {
    if (ChatWindow* window = find(convId)) remove(window);
}

void ChatWindows::discardAll() {
    while (!m_windows.isEmpty()) remove(m_windows.constLast());
}

void ChatWindows::closeHidden() {
    const QStringList open = ids();
    for (const QString& convId : open) {
        if (m_client->m_hiddenChats->contains(convId)) close(convId);
    }
}

void ChatWindows::remove(ChatWindow* window) {
    const int row = int(m_windows.indexOf(window));
    if (row < 0) return;
    window->hide();
    beginRemoveRows({}, row, row);
    m_windows.removeAt(row);
    endRemoveRows();
    window->deleteLater();
    emit countChanged();
    emit stateChanged();
}

void ChatWindows::refresh() {
    for (ChatWindow* window : std::as_const(m_windows)) window->refresh();
}

void ChatWindows::applySendKey(bool ctrlEnterSends) {
    for (ChatWindow* window : std::as_const(m_windows)) window->composer()->setCtrlEnterSends(ctrlEnterSends);
}

void ChatWindows::refreshPresence() {
    for (ChatWindow* window : std::as_const(m_windows)) window->fetchPresence();
}

void ChatWindows::persistAll() {
    for (ChatWindow* window : std::as_const(m_windows)) window->persistDraft();
}

bool ChatWindows::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::Close) return false;
    for (ChatWindow* window : std::as_const(m_windows)) {
        if (window->surface() != watched) continue;
        close(window->conversationId());
        return true;
    }
    return false;
}

}
