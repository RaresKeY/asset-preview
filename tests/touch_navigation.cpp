#include "touch/window.h"
#include "touch/picture.h"
#include "touch/read.h"
#include "theme.h"
#include <QAbstractButton>
#include <QFile>
#include <QFileOpenEvent>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QThread>
#include <QTest>
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"Failed at %d: %s\n",__LINE__,#expr); return 1; } } while (false)

static bool waitFor(const std::function<bool()>& ready) {
    QElapsedTimer timer;
    timer.start();
    do {
        QApplication::processEvents();
        if (ready()) return true;
        QThread::msleep(5);
    } while (timer.elapsed()<8000);
    return false;
}

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    Theme::apply("dark");
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto image=QUrl::fromLocalFile(dir.filePath("Sunwaker · 49.png"));
    const auto notes=QUrl::fromLocalFile(dir.filePath("Notes de montage.txt"));
    const auto bytes=QUrl::fromLocalFile(dir.filePath("Bad.bin"));
    auto write=[](const QUrl& url,const QByteArray& data) {
        QFile file(url.toLocalFile());
        return file.open(QIODevice::WriteOnly) && file.write(data)==data.size();
    };
    touch::Window window;
    auto* list=window.findChild<QListWidget*>("files");
    auto* picture=static_cast<touch::Picture*>(window.findChild<QWidget*>("image"));
    auto* text=window.findChild<QPlainTextEdit*>("document");
    auto* message=window.findChild<QLabel*>("status");
    auto* title=window.findChild<QLabel*>("title");
    auto* count=window.findChild<QLabel*>("count");
    auto button=[&](const char* name) { return window.findChild<QAbstractButton*>(name); };
    CHECK(list && text && picture && message && title && count);
    CHECK(!touch::supportedLocation(QUrl("https://example.com/a.txt")));
    CHECK(!touch::supportedLocation(QUrl("file://nas/path/file.png")));
    CHECK(!touch::supportedLocation(QUrl("file:////nas/a.png")));
    CHECK(!touch::read(bytes).error.isEmpty());
    CHECK(write(bytes,QByteArray("A\0B",3)));
    CHECK(!touch::read(bytes).error.isEmpty());
    CHECK(write(bytes,QByteArray("\xff\xff",2)));
    CHECK(!touch::read(bytes).error.isEmpty());
    CHECK(write(bytes,QByteArray(256*1024+1,'z')));
    CHECK(!touch::read(bytes).error.isEmpty());
    CHECK(write(notes,"Éclairage\n\n<em>Golden hour</em>\n"));
    CHECK(touch::read(notes).text.startsWith("Éclairage"));
    QImage source(3072,1536,QImage::Format_RGB32);
    source.fill(QColor("#d57545"));
    CHECK(source.save(image.toLocalFile()));
    CHECK(touch::read(image).image.size()==QSize(2048,1024));
    const auto example=qEnvironmentVariable("ASSET_PREVIEW_TOUCH_IMAGE");
    if (!example.isEmpty()) {
        CHECK(QFile::remove(image.toLocalFile()));
        CHECK(QFile::copy(example,image.toLocalFile()));
    }
    auto capture=[&](const char* name) {
        const auto path=qEnvironmentVariable("ASSET_PREVIEW_EVIDENCE_DIR");
        if (path.isEmpty()) return true;
        QApplication::processEvents();
        return window.grab().save(QDir(path).filePath(name));
    };
    window.resize(390,844);
    window.show();
    CHECK(waitFor([&] {return button("choose")->isVisible();}));
    CHECK(capture("touch-start.png"));
    window.open({notes});
    CHECK(waitFor([&] {return text->isVisible();}));
    CHECK(text->isReadOnly() && text->toPlainText().contains("<em>"));
    QFileOpenEvent fileOpen(image);
    QApplication::sendEvent(&app,&fileOpen);
    CHECK(waitFor([&] {return picture->hasImage();}));
    CHECK(list->count()==2 && text->toPlainText().isEmpty());
    CHECK(capture("touch-portrait.png"));
    auto* screen=QTest::createTouchDevice();
    // The default offscreen screen is only 400 logical pixels high at 2×.
    // Touch injection must land in the visible portion of the window.
    const auto center=QPoint(picture->width()/2,120);
    auto gesture=QTest::touchEvent(picture,screen,false);
    gesture.press(0,center-QPoint(40,0)).press(1,center+QPoint(40,0)).commit();
    gesture.move(0,center-QPoint(80,0)).move(1,center+QPoint(80,0)).commit();
    gesture.release(0,center-QPoint(80,0)).release(1,center+QPoint(80,0)).commit();
    CHECK(waitFor([&] {return picture->zoom()>1.8;}));
    gesture.press(0,center).commit();
    gesture.move(0,center+QPoint(85,0)).commit();
    gesture.release(0,center+QPoint(85,0)).commit();
    CHECK(list->currentRow()==1);
    button("fit")->click();
    gesture.press(0,center).commit();
    gesture.move(0,center+QPoint(85,0)).commit();
    gesture.release(0,center+QPoint(85,0)).commit();
    CHECK(waitFor([&] {return text->isVisible() && list->currentRow()==0;}));
    button("next")->click();
    CHECK(waitFor([&] {return picture->hasImage();}));
    button("plus")->click();
    CHECK(picture->zoom()==2);
    window.resize(844,390);
    CHECK(waitFor([&] {return window.width()==844;}));
    CHECK(picture->zoom()==2);
    button("fit")->click();
    CHECK(picture->zoom()==1 && !button("minus")->isEnabled());
    CHECK(capture("touch-landscape.png"));
    window.resize(320,568);
    CHECK(waitFor([&] {return window.width()==320;}));
    for (const char* name:{"previous","minus","fit","plus","next","open","back"}) {
        const auto* b=button(name);
        CHECK(b->isVisible() && b->width()>=44 && b->height()>=44);
        CHECK(window.rect().contains(QRect(b->mapTo(&window,QPoint()),b->size())));
    }
    const auto next=button("next")->geometry();
    const auto currentTitle=title->accessibleName();
    const auto currentCount=count->text();
    for (int i=0;i<12;++i) {
        button("previous")->click();
        CHECK(!message->isVisible() && picture->isVisible() && picture->hasImage());
        CHECK(title->accessibleName()==currentTitle && count->text()==currentCount);
        button("next")->click();
    }
    button("previous")->click();
    CHECK(waitFor([&] {return text->isVisible();}));
    CHECK(!picture->hasImage() && button("next")->geometry()==next);
    CHECK(title->accessibleName()==notes.fileName() && count->text()=="1 / 2");
    window.open({image,notes,image});
    CHECK(list->count()==2);
    window.hide();
    QApplication::processEvents();
    CHECK(!picture->hasImage() && text->toPlainText().isEmpty());
    QTest::qWait(160);
    CHECK(!picture->hasImage() && text->toPlainText().isEmpty());
    window.show();
    CHECK(waitFor([&] {return picture->hasImage();}));
    window.hide();
    CHECK(!picture->hasImage());
    window.show();
    CHECK(waitFor([&] {return picture->hasImage();}));
    button("back")->click();
    CHECK(list->isVisible() && !picture->hasImage());
    Theme::apply("light");
    window.resize(390,844);
    CHECK(waitFor([&] {return window.width()==390;}));
    CHECK(capture("touch-files.png"));
    for (const auto* name:{"title","count"}) {
        auto* widget=window.findChild<QLabel*>(name);
        CHECK(widget->palette().windowText().color().lightness()<100);
    }
    window.open({bytes});
    CHECK(waitFor([&] {return message->isVisible() && message->text().contains("256 KiB");}));
    button("back")->click();
    button("clear")->click();
    CHECK(list->count()==0 && button("choose")->isVisible() && QFile::exists(notes.toLocalFile()));
    QList<QUrl> many;
    for (int i=0;i<75;++i) many.append(QUrl::fromLocalFile(dir.filePath(QString::number(i))));
    window.open(many);
    CHECK(list->count()==64 && list->currentRow()==63 && list->item(0)->text()=="11");
}
