#pragma once

#include <QtQml/qqmlregistration.h>

#include "models/message_model.h"
#include "models/rich_composer.h"
#include "views/chat_composer_views.h"
#include "views/chat_reaction_views.h"

#include <QAbstractListModel>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace Zalos::Core::Network {

class ZaloClient;
class ChatWindows;

class ChatWindow : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Opened through ZaloClient.chatWindows")

    Q_PROPERTY(QString conversationId READ conversationId CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::MessageModel* messageModel READ messageModel CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::RichComposer* composer READ composer CONSTANT FINAL)
    Q_PROPERTY(int slot READ slot CONSTANT FINAL)
    Q_PROPERTY(int savedWidth READ savedWidth CONSTANT FINAL)
    Q_PROPERTY(int savedHeight READ savedHeight CONSTANT FINAL)
    Q_PROPERTY(QString name READ name NOTIFY infoChanged FINAL)
    Q_PROPERTY(QString avatar READ avatar NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool isGroup READ isGroup NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool isCloud READ isCloud NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool isOfficial READ isOfficial NOTIFY infoChanged FINAL)
    Q_PROPERTY(int memberCount READ memberCount NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool online READ online NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool typing READ typing NOTIFY infoChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY infoChanged FINAL)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY infoChanged FINAL)
    Q_PROPERTY(bool blocked READ blocked NOTIFY infoChanged FINAL)
    Q_PROPERTY(QString lockReason READ lockReason NOTIFY infoChanged FINAL)
    Q_PROPERTY(QVariantMap replyTarget READ replyTarget NOTIFY replyTargetChanged FINAL)
    Q_PROPERTY(bool loadingHistory READ loadingHistory NOTIFY loadingHistoryChanged FINAL)
    Q_PROPERTY(bool historyExhausted READ historyExhausted NOTIFY loadingHistoryChanged FINAL)
    Q_PROPERTY(QString draftText READ draftText WRITE setDraftText NOTIFY draftTextChanged FINAL)

public:
    ChatWindow(ZaloClient* client, ChatWindows* windows, const QString& convId, int slot);

    QString conversationId() const { return m_convId; }
    Models::MessageModel* messageModel() const { return m_model; }
    Models::RichComposer* composer() const { return m_composer; }
    int slot() const { return m_slot; }
    int savedWidth() const;
    int savedHeight() const;
    QString name() const;
    QString avatar() const;
    bool isGroup() const;
    bool isCloud() const;
    bool isOfficial() const;
    int memberCount() const;
    bool online() const;
    bool typing() const;
    QString status() const;
    QString subtitle() const;
    bool blocked() const;
    QString lockReason() const;
    QVariantMap replyTarget() const { return m_replyTarget; }
    bool loadingHistory() const { return m_loading; }
    bool historyExhausted() const;
    QString draftText() const { return m_draft; }
    void setDraftText(const QString& text);

    QQuickWindow* surface() const { return m_window.data(); }
    bool active() const;
    bool viewing() const;
    void load();
    void setLoading(bool loading);
    void refresh();
    void hide();
    void fetchPresence();
    void setLastOnline(qint64 lastOnline);
    void persistDraft();
    void updateViewing();

    Q_INVOKABLE bool send(const QString& text, const QVariantList& mentions, const QStringList& attachmentUrls);
    Q_INVOKABLE void sendQuick(const QString& text, const QVariantList& mentions = {});
    Q_INVOKABLE void sendSticker(const QVariantMap& sticker);
    Q_INVOKABLE void sendStickerItem(qint64 stickerId, qint64 cateId, int type);
    Q_INVOKABLE void sendGif(const QString& url);
    Q_INVOKABLE void setReply(const QString& msgId);
    Q_INVOKABLE void clearReply();
    Q_INVOKABLE void react(const QString& msgId, const QString& reactionKey);
    Q_INVOKABLE void removeMyReaction(const QString& msgId);
    Q_INVOKABLE void recall(const QString& msgId);
    Q_INVOKABLE void deleteForMe(const QString& msgId);
    Q_INVOKABLE void deleteForEveryone(const QString& msgId);
    Q_INVOKABLE void resend(const QString& localId, const QString& text);
    Q_INVOKABLE void remind(const QString& msgId, const QString& preset);
    Q_INVOKABLE void saveAlbum(const QString& msgId);
    Q_INVOKABLE bool canModerate() const;
    Q_INVOKABLE QVariantMap menuInfoFor(const QString& msgId) const;
    Q_INVOKABLE Zalos::Core::Views::ReactionDetailView* reactionDetailView(const QString& msgId);
    Q_INVOKABLE void loadOlder();
    Q_INVOKABLE void setAtEnd(bool atEnd);
    Q_INVOKABLE void notifyTyping();
    Q_INVOKABLE void restoreMentions();
    Q_INVOKABLE bool pasteClipboard();
    Q_INVOKABLE void undoSend(int batchId, QQuickTextDocument* document, Zalos::Core::Views::DraftAttachmentModel* attachments);
    Q_INVOKABLE void openInMain(const QString& msgId = QString(), const QString& convId = QString());
    Q_INVOKABLE void raiseMain();
    Q_INVOKABLE void attach(QQuickWindow* window);
    Q_INVOKABLE void saveSize(int width, int height);
    Q_INVOKABLE void close();

signals:
    void infoChanged();
    void replyTargetChanged();
    void loadingHistoryChanged();
    void draftTextChanged();
    void attachmentsPasted(const QVariantList& items);
    void raiseRequested();

private:
    bool owns(const QString& msgId) const;
    void revalidateReply();
    void markViewed();

    ZaloClient* m_client;
    ChatWindows* m_windows;
    QString m_convId;
    QString m_openedName;
    QString m_openedAvatar;
    Models::MessageModel* m_model;
    Models::RichComposer* m_composer;
    QPointer<QQuickWindow> m_window;
    Views::ReactionDetailView* m_reactionView{nullptr};
    QVariantMap m_replyTarget;
    QString m_draft;
    QString m_initialDraft;
    qint64 m_lastTypingSent{0};
    qint64 m_lastOnline{0};
    int m_slot;
    bool m_loading{false};
    bool m_atEnd{true};
    bool m_viewing{false};
};

class ChatWindows : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Read it from ZaloClient.chatWindows")

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    Q_PROPERTY(bool active READ anyActive NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool shown READ anyShown NOTIFY stateChanged FINAL)

public:
    enum Role { ChatWindowRole = Qt::UserRole + 1 };

    explicit ChatWindows(ZaloClient* client);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_windows.size()); }
    bool anyActive() const;
    bool anyShown() const;
    bool isOpen(const QString& convId) const { return find(convId) != nullptr; }
    bool isActive(const QString& convId) const;
    bool isViewing(const QString& convId) const;
    QStringList ids() const;
    ChatWindow* find(const QString& convId) const;

    Q_INVOKABLE bool canOpen(const QString& convId) const;
    Q_INVOKABLE void open(const QString& convId);
    Q_INVOKABLE Zalos::Core::Network::ChatWindow* windowFor(const QString& convId) const { return find(convId); }
    Q_INVOKABLE void close(const QString& convId);
    Q_INVOKABLE void closeAll();

    void discard(const QString& convId);
    void discardAll();
    void closeHidden();
    void refresh();
    void applySendKey(bool ctrlEnterSends);
    void refreshPresence();
    void noteState() { emit stateChanged(); }

    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void countChanged();
    void stateChanged();
    void windowAttached(QQuickWindow* window);

private:
    void remove(ChatWindow* window);
    void persistAll();

    ZaloClient* m_client;
    QList<ChatWindow*> m_windows;
};

}
