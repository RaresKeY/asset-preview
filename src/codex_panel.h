#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QPointer>
class AgyChannels;
class QLabel;
class QVBoxLayout;
class CodexPanel final : public QWidget {
    Q_OBJECT
public:
    explicit CodexPanel(AgyChannels& channels,QWidget* parent=nullptr);
    ~CodexPanel() override;
    bool attach(const QJsonObject& origin);
    void detach();
    bool pasteImage(const QString& path, const QString& context={});
    QJsonObject describe(QWidget* relativeTo) const;
    bool ownsFocus() const;
private:
    void terminalExited(QObject* terminal);
    AgyChannels& channels;
    QLabel* status;
    QVBoxLayout* layout;
    QPointer<QObject> part;
    QObject* partIdentity=nullptr;
    QJsonObject origin;
    QPointer<QWidget> terminalWidget;
    bool exited=false;
    struct Session { QPointer<QObject> part; QObject* identity; QPointer<QWidget> widget; QJsonObject origin; bool exited; };
    QList<Session> retained;
};
// A registration contains at most one provider origin. Legacy Codex objects keep their wire shape.
QString validateAgentOrigin(const QJsonObject& registration);
QJsonObject agentOrigin(const QJsonObject& registration);
