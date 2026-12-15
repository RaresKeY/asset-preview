#pragma once
#include <QHash>
#include <QJsonArray>
#include <QPointer>
#include <QScrollArea>
#include <QVector>
#include <functional>
#include <utility>
class QComboBox;
class QLabel;
class QVBoxLayout;

// The panesById exist for every project. Only intersecting panesById own live previews.
class ProjectGrid final : public QScrollArea {
public:
    explicit ProjectGrid(QWidget* parent=nullptr);
    void setProjects(const QJsonArray&,int density);
    QStringList visibleIds() const;
    QString adjacentHovered(int delta) const;
    void attach(const QString& id,QWidget* card);
    QWidget* cardParent(const QString& id) const;
    int count() const { return order.size(); }
    QJsonObject describe(QWidget* window) const;
    std::function<void()> viewportChanged;
    std::function<void(QString,QString)> chosen;
protected:
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent*) override;
private:
    struct Slot {
        QWidget* pane=nullptr;
        QLabel* label=nullptr;
        QLabel* mark=nullptr;
        QLabel* empty=nullptr;
        QComboBox* choices=nullptr;
        QVBoxLayout* body=nullptr;
        QPointer<QWidget> card;
        QString current;
        QString labelText;
        QVector<std::pair<QString,QString>> choicesEntries;
        int elidedWidth=-1;
        bool labelDirty=true;
        bool layoutDirty=true;
    };
    void reflow();
    void updateLabel(Slot&,bool force=false);
    void syncLoading();
    void schedule();
    void detach(Slot&);
    QWidget* content;
    QLabel* emptyState;
    QHash<QString,Slot> panesById;
    QStringList order;
    QStringList notifiedVisible;
    int density=0,columns=1,rows=1;
    int layoutWidth=-1,layoutHeight=-1,layoutDensity=-1;
    bool layoutDirty=true;
    bool layoutVisible=false;
    bool hasNotifiedVisible=false;
    bool pending=false;
};
