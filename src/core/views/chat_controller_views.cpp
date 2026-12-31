#include "views/chat_controller_views.h"

#include "models/message_model.h"
#include "models/rich_composer.h"
#include "network/zalo_client.h"

namespace Zalos::Core::Views {

ChatController::ChatController(Network::ZaloClient* client, Network::MessageScheduler* scheduler)
    : QObject(client), m_client(client), m_delay(new Network::SendDelay(client, this)), m_scheduler(scheduler) {}

bool ChatController::submitComposer(const QString& text, const QVariantList& mentions, const QStringList& attachmentUrls) {
    if (m_client->messageModel()->currentConversationId() != m_client->currentConversationId()) return false;
    return submit(m_client->currentConversationId(), *m_client->composer(), text, mentions, attachmentUrls, nullptr);
}

bool ChatController::submit(const QString& convId, Models::RichComposer& composer, const QString& text,
                            const QVariantList& mentions, const QStringList& attachmentUrls, QVariantMap* windowReply) {
    composer.flushPreedit();
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() && attachmentUrls.isEmpty()) return false;
    if (!attachmentUrls.isEmpty() && !m_client->canSendFiles(attachmentUrls)) return false;
    const QVariantList styles = composer.styles();
    const bool sent = m_delay->collect([&]() {
        if (attachmentUrls.isEmpty()) return m_client->sendComposedTo(convId, text, mentions, styles, windowReply);
        const bool singleImage = attachmentUrls.size() == 1 && !trimmed.isEmpty()
                                 && m_client->fileInfoForUrl(attachmentUrls.first()).value(QStringLiteral("isImage")).toBool();
        const bool mentionedGif = singleImage && !mentions.isEmpty() && m_client->isGroupThread(convId)
                                  && attachmentUrls.first().endsWith(QLatin1String(".gif"), Qt::CaseInsensitive);
        if (singleImage && !mentionedGif && m_client->textFitsOneMessage(trimmed, styles)) {
            m_client->sendCaptionedPhotoTo(convId, attachmentUrls.first(), text, mentions);
        } else {
            if (!trimmed.isEmpty() && !m_client->sendComposedTo(convId, text, mentions, styles, windowReply)) return false;
            m_client->sendPhotoAlbumTo(convId, attachmentUrls);
        }
        return true;
    });
    if (!sent) return false;
    if (!windowReply) m_client->setDraft(convId, QString());
    composer.resetPreedit();
    composer.clearFormatting(0, 0);
    return true;
}

QVariantMap ChatController::menuInfoFor(const QString& msgId) const {
    return menuInfo(*m_client->messageModel(), msgId);
}

QVariantMap ChatController::menuInfo(const Models::MessageModel& model, const QString& msgId) const {
    const QVariantMap item = model.getMessageById(msgId);
    return {
        {QStringLiteral("hasMenu"), item.value(QStringLiteral("hasMenu")).toBool()},
        {QStringLiteral("canReact"), item.value(QStringLiteral("canReact")).toBool()},
        {QStringLiteral("canReply"), item.value(QStringLiteral("canReply")).toBool()},
        {QStringLiteral("canForward"), item.value(QStringLiteral("canForward")).toBool()},
        {QStringLiteral("canCopy"), item.value(QStringLiteral("canCopy")).toBool()},
        {QStringLiteral("albumCount"), int(model.albumUrls(msgId).size())},
        {QStringLiteral("hasCoords"), item.value(QStringLiteral("hasCoords")).toBool()},
        {QStringLiteral("lat"), item.value(QStringLiteral("lat")).toDouble()},
        {QStringLiteral("lng"), item.value(QStringLiteral("lng")).toDouble()},
        {QStringLiteral("bankBin"), qRound(item.value(QStringLiteral("bankBin")).toDouble())},
        {QStringLiteral("bankName"), item.value(QStringLiteral("bankName")).toString()},
        {QStringLiteral("bankAccount"), item.value(QStringLiteral("bankAccount")).toString()},
        {QStringLiteral("bankHolder"), item.value(QStringLiteral("bankHolder")).toString()},
    };
}

QVariantMap ChatController::switchConversation(const QString& previousConvId, const QString& previousDraft) {
    if (!previousConvId.isEmpty()) m_client->setDraft(previousConvId, previousDraft);
    const int markerRow = m_client->messageModel()->unreadMarkerRow();
    const QString anchorId = markerRow < 0 ? m_client->scrollAnchor(m_client->currentConversationId()) : QString();
    const int anchorRow = anchorId.isEmpty() ? -1 : m_client->messageModel()->rowOfMessage(anchorId);
    const int scrollRow = markerRow >= 0 ? markerRow : anchorRow;
    return {
        {QStringLiteral("scrollRow"), scrollRow},
        {QStringLiteral("stickToBottom"), markerRow < 0 && anchorRow < 0},
    };
}

}
