#pragma once
#include <QCache>
#include <QImage>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <atomic>

class QAbstractButton;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QStackedWidget;

namespace touch {
class Picture;
struct Document;
class Window final : public QWidget {
public:
    Window();
    ~Window() override;
    void open(const QList<QUrl>& urls);
protected:
    void hideEvent(QHideEvent*) override;
    void showEvent(QShowEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    void pick();
    void browse();
    void select(int row);
    void release();
    void refresh();
    void showOpening();
    void finish(Document doc,QImage thumbnail);
    void updateLabels();
    void updateTitle();
    void updateZoom();
    void clearPreview();
    void cancel();

    QStackedWidget* pages;
    QListWidget* list;
    QPlainTextEdit* text;
    Picture* picture;
    QWidget *welcome,*footer;
    QLabel *title,*position,*message;
    QAbstractButton *back,*add,*clear,*prev,*next,*out,*fit,*in;
    QThreadPool pool;
    QTimer opening;
    QCache<QString,QImage> thumbs{2*1024*1024};
    std::atomic<quint64> serial{0};
    int selected=-1;
    bool asleep=false;
};
}
