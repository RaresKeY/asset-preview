#pragma once
#include <QCache>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QProcess;

// Only the conversation UUID is durable. A tool publication supplies the local
// listener and credential for that session for the lifetime of this service.
class AgyChannels {
public:
    void remember(const QString& id,const QJsonObject& channel);
    QProcessEnvironment environment(const QString& id) const;
private:
    struct Channel { QString address, token; QByteArray inode; };
    QCache<QString,Channel> channels{256};
};

class AgyConversation final : public QWidget {
public:
    AgyConversation(QString id,AgyChannels& channels,QWidget* parent);
    void pasteReference(const QString& path,const QString& context);
    bool canRelease() const;
    int visibleSteps() const { return steps; }
protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
private:
    void refresh();
    void send();
    QString id, path;
    AgyChannels& channels;
    QPlainTextEdit *history, *draft;
    QLabel* status;
    QPushButton* sendButton;
    QFileSystemWatcher watcher;
    QTimer debounce;
    QProcess* pending=nullptr;
    int steps=0;
};
