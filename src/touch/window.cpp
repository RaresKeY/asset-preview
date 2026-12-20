#include "window.h"
#include "picture.h"
#include "read.h"
#include "preview_row.h"
#include <QFileDialog>
#include <QFileOpenEvent>
#include <QImageReader>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScroller>
#include <QStackedWidget>
#include <QStyleHints>
#include <QSvgRenderer>

namespace touch {
namespace {
using Chrome::Symbol;
constexpr auto location=Qt::UserRole;
constexpr int limit=64;

QLabel* label(const QString& value,int size,QFont::Weight weight=QFont::Normal) {
    auto* result=new QLabel(value);
    result->setTextFormat(Qt::PlainText);
    result->setFont(Library::type(result->font(),size,weight));
    result->setAlignment(Qt::AlignCenter);
    return result;
}

QAbstractButton* action(QBoxLayout* layout,const QString& name,const QString& description,Symbol glyph) {
    auto* button=new QToolButton;
    button->setObjectName(name);
    button->setAccessibleName(description);
    button->setToolTip(description);
    button->setIcon(Chrome::icon(glyph));
    button->setIconSize({22,22});
    button->setFixedSize(46,46);
    layout->addWidget(button);
    return button;
}

QPushButton* opener(const QString& caption) {
    auto* button=new QPushButton(Chrome::icon(Symbol::Open),caption);
    button->setProperty("primary",true);
    button->setIconSize({20,20});
    button->setFont(Library::type(button->font(),15,QFont::DemiBold));
    button->setMinimumHeight(46);
    return button;
}

void kinetic(QAbstractScrollArea* view) {
    view->setFrameShape(QFrame::NoFrame);
    QScroller::grabGesture(view->viewport(),QScroller::TouchGesture);
}
}

Window::Window() {
    setWindowTitle("Asset Preview");
    setMinimumSize(300,240);
    resize(390,780);
    QImageReader::setAllocationLimit(64);
    pool.setMaxThreadCount(1);
    opening.setSingleShot(true);
    opening.setInterval(120);
    connect(&opening,&QTimer::timeout,this,&Window::showOpening);
    setStyleSheet(Theme::actions()+Theme::scrollBar()+QStringLiteral(R"(
        QToolButton { border: 1px solid transparent; background: transparent; border-radius: 13px; }
        QToolButton:focus { border-color: palette(highlight); }
        QToolButton:pressed { background: palette(midlight); }
        QPushButton { font-weight: 600; border-radius: 13px; padding: 0 14px; }
        QPushButton[primary=true] { background: palette(highlight); color: palette(highlighted-text); border: none; }
        QPushButton[primary=true]:pressed { border: 2px solid palette(highlighted-text); }
        QListWidget { background: transparent; outline: none; }
        QPlainTextEdit { padding: 12px; }
    )"));
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    auto* header=new QHBoxLayout;
    layout->addLayout(header);
    header->setSpacing(4);
    header->setContentsMargins(10,8,14,8);
    back=action(header,"back","All files",Symbol::Back);
    title=label({},18,QFont::DemiBold);
    title->setObjectName("title");
    title->setMargin(5);
    title->setAlignment(Qt::AlignVCenter|Qt::AlignLeading);
    title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    header->addWidget(title,1);
    add=opener("Open");
    add->setObjectName("open");
    header->addWidget(add);

    pages=new QStackedWidget;
    layout->addWidget(pages,1);
    welcome=new QWidget;
    auto* empty=new QVBoxLayout(welcome);
    empty->setSpacing(12);
    empty->addStretch(3);
    QPixmap mark(256,256);
    mark.fill(Qt::transparent);
    QSvgRenderer renderer(QStringLiteral(":/icon.svg"));
    QPainter painter(&mark);
    renderer.render(&painter);
    painter.end();
    setWindowIcon(QIcon(mark));
    auto* logo=new QLabel;
    logo->setPixmap(mark.scaled(88,88,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    empty->addWidget(logo,0,Qt::AlignCenter);
    empty->addWidget(label("Asset Preview",26,QFont::Bold));
    auto* hint=label("View images and text on this device.",15);
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    empty->addWidget(hint);
    empty->addSpacing(10);
    auto* first=opener("Open files");
    first->setObjectName("choose");
    empty->addWidget(first,0,Qt::AlignCenter);
    empty->addStretch(4);
    pages->addWidget(welcome);

    list=new QListWidget;
    kinetic(list);
    list->setObjectName("files");
    list->setUniformItemSizes(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setStyleSheet("QListWidget { padding: 0 10px; }");
    auto* row=new Library::PreviewRow(list);
    row->thumbnail=[this](const QString& key) {
        const auto* image=thumbs.object(key);
        return image?*image:QImage();
    };
    list->setItemDelegate(row);
    pages->addWidget(list);
    picture=new Picture(pages);
    picture->setObjectName("image");
    pages->addWidget(picture);
    text=new QPlainTextEdit;
    text->setReadOnly(true);
    text->setObjectName("document");
    text->setAccessibleName("Text preview");
    text->setFont(Library::type(font(),16));
    kinetic(text);
    pages->addWidget(text);
    message=label({},16);
    message->setObjectName("status");
    message->setMargin(18);
    message->setWordWrap(true);
    message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    pages->addWidget(message);

    footer=new QWidget;
    layout->addWidget(footer);
    auto* controls=new QHBoxLayout(footer);
    controls->setContentsMargins(6,6,6,6);
    controls->setSpacing(0);
    prev=action(controls,"previous","Previous file",Symbol::Back);
    position=label({},14,QFont::DemiBold);
    position->setMargin(4);
    position->setObjectName("count");
    controls->addWidget(position);
    controls->addStretch();
    out=action(controls,"minus","Zoom out",Symbol::ZoomOut);
    fit=action(controls,"fit","Fit image",Symbol::Fit);
    in=action(controls,"plus","Zoom in",Symbol::ZoomIn);
    controls->addStretch();
    next=action(controls,"next","Next file",Symbol::Forward);
    clear=new QPushButton("Clear list");
    clear->setObjectName("clear");
    clear->setMinimumHeight(46);
    controls->addWidget(clear);

    connect(first,&QPushButton::clicked,this,&Window::pick);
    connect(add,&QAbstractButton::clicked,this,&Window::pick);
    connect(back,&QAbstractButton::clicked,this,&Window::browse);
    connect(clear,&QAbstractButton::clicked,this,[this] { list->clear(); thumbs.clear(); browse(); });
    connect(list,&QListWidget::itemClicked,this,[this](QListWidgetItem* item) { select(list->row(item)); });
    connect(list,&QListWidget::itemActivated,this,[this](QListWidgetItem* item) {
        if (selected<0) select(list->row(item));
    });
    connect(prev,&QAbstractButton::clicked,this,[this] { select(selected-1); });
    connect(next,&QAbstractButton::clicked,this,[this] { select(selected+1); });
    connect(out,&QAbstractButton::clicked,this,[this] { picture->zoomBy(.5); });
    connect(in,&QAbstractButton::clicked,this,[this] { picture->zoomBy(2); });
    connect(fit,&QAbstractButton::clicked,this,[this] { picture->fit(); });
    picture->step=[this](int delta) { select(selected+delta); };
    picture->changed=[this] { updateZoom(); };

    connect(qApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
        const bool suspended=state==Qt::ApplicationSuspended || state==Qt::ApplicationHidden;
        if (suspended==asleep) return;
        asleep=suspended;
        if (asleep) release();
        else if (isVisible()) refresh();
    });
    qApp->installEventFilter(this);
    browse();
}

Window::~Window() {
    qApp->removeEventFilter(this);
    cancel();
    pool.waitForDone();
}

void Window::pick() {
    auto* dialog=new QFileDialog(this,"Open files");
    dialog->setFileMode(QFileDialog::ExistingFiles);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog,&QFileDialog::urlsSelected,this,&Window::open);
    dialog->open();
}

bool Window::eventFilter(QObject* target,QEvent* event) {
    if (target==qApp && event->type()==QEvent::ApplicationPaletteChange) {
        // Re-resolve palette() in the stylesheet after an appearance change.
        setStyleSheet(styleSheet());
        list->viewport()->update();
    }
    if (target==title && event->type()==QEvent::Resize) updateTitle();
    if (target==qApp && event->type()==QEvent::FileOpen) {
        const auto url=static_cast<QFileOpenEvent*>(event)->url();
        if (supportedLocation(url)) {
            QTimer::singleShot(0,this,[this,url] { open({url}); });
            return true;
        }
    }
    return QWidget::eventFilter(target,event);
}

void Window::open(const QList<QUrl>& urls) {
    int row=-1;
    for (const auto& url:urls) {
        if (!supportedLocation(url)) continue;
        row=0;
        while (row<list->count() && list->item(row)->data(location).toUrl()!=url) ++row;
        if (row==list->count()) {
            if (row==limit) {
                thumbs.remove(list->item(0)->data(Library::PreviewRow::ThumbnailId).toString());
                delete list->takeItem(0);
                --row;
            }
            const auto name=url.fileName(QUrl::FullyDecoded).section('/',-1);
            auto* entry=new QListWidgetItem(Chrome::icon(Symbol::File),name.isEmpty()?"Document":name,list);
            entry->setData(location,url);
            entry->setData(Library::PreviewRow::ThumbnailId,url.toString(QUrl::FullyEncoded));
            entry->setData(Qt::AccessibleDescriptionRole,url.isLocalFile()?QFileInfo(url.toLocalFile()).path():"On this device");
        }
    }
    if (row>=0) select(row);
}

void Window::cancel() {
    ++serial;
    pool.clear();
    opening.stop();
    clearPreview();
}

void Window::clearPreview() {
    if (picture->hasImage()) picture->setImage({});
    if (!text->document()->isEmpty()) text->clear();
}

void Window::release() {
    cancel();
    thumbs.clear();
    if (selected>=0) {
        message->setText("Opening…");
        pages->setCurrentWidget(message);
    }
}

void Window::browse() {
    selected=-1;
    cancel();
    pages->setCurrentWidget(list->count()?static_cast<QWidget*>(list):welcome);
    refresh();
    if (list->count()) list->setFocus();
}

void Window::select(int row) {
    if (row<0 || row>=list->count()) return;
    selected=row;
    list->setCurrentRow(row);
    refresh();
}

void Window::updateLabels() {
    title->setAccessibleName(selected<0?QString("Files"):list->item(selected)->text());
    position->setText(selected>=0?QString("%1 / %2").arg(selected+1).arg(list->count()):
                      list->count()==1?"1 file":QString("%1 files").arg(list->count()));
    updateTitle();
}
void Window::updateTitle() {
    const auto name=title->accessibleName();
    title->setText(title->fontMetrics().elidedText(name,Qt::ElideMiddle,qMax(0,title->width()-2*title->margin())));
}
void Window::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateTitle();
}
void Window::updateZoom() {
    fit->setEnabled(picture->hasImage() && picture->zoom()>1);
    out->setEnabled(fit->isEnabled());
    in->setEnabled(picture->hasImage() && picture->zoom()<8);
}

void Window::refresh() {
    const bool viewing=selected>=0;
    back->setVisible(viewing);
    add->setVisible(list->count());
    title->setVisible(list->count());
    footer->setVisible(list->count());
    clear->setVisible(!viewing);
    for (auto* button:{prev,next,out,in,fit}) button->setVisible(viewing);
    prev->setEnabled(selected>0);
    next->setEnabled(selected+1<list->count());
    position->setFixedWidth(viewing?66:90);
    layout()->activate();
    if (!viewing || asleep || !isVisible()) {
        updateLabels();
        return;
    }
    ++serial;
    pool.clear();
    // Keep the displayed file, title and count together through quick switches.
    // Repeated input must not postpone feedback for a slow read indefinitely.
    if (pages->currentWidget()==picture || pages->currentWidget()==text) {
        if (!opening.isActive()) opening.start();
    } else showOpening();
    const auto url=list->item(selected)->data(location).toUrl();
    // One active read and at most one pending request. A late result may never
    // replace a newer selection or repopulate a hidden window.
    pool.start([this,url,ticket=serial.load()] {
        if (ticket!=serial) return;
        auto result=read(url);
        if (ticket!=serial) return;
        QImage thumbnail;
        if (!result.image.isNull())
            thumbnail=result.image.scaled(144,108,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        if (ticket!=serial) return;
        QMetaObject::invokeMethod(this,[this,ticket,doc=std::move(result),small=std::move(thumbnail)]() mutable {
            if (ticket==serial) finish(std::move(doc),std::move(small));
        },Qt::QueuedConnection);
    });
}

void Window::showOpening() {
    updateLabels();
    message->setText("Opening…");
    pages->setCurrentWidget(message);
    clearPreview();
}

void Window::finish(Document doc,QImage small) {
    opening.stop();
    updateLabels();
    auto* entry=list->item(selected);
    const auto key=entry->data(Library::PreviewRow::ThumbnailId).toString();
    thumbs.remove(key);
    if (!doc.error.isEmpty()) {
        clearPreview();
        message->setText(doc.error);
        pages->setCurrentWidget(message);
        entry->setData(Qt::AccessibleDescriptionRole,doc.error);
        return;
    }
    entry->setData(Qt::AccessibleDescriptionRole,doc.detail);
    if (doc.image.isNull()) {
        if (picture->hasImage()) picture->setImage({});
        text->setPlainText(doc.text);
        pages->setCurrentWidget(text);
        return;
    }
    if (!text->document()->isEmpty()) text->clear();
    if (!small.isNull()) thumbs.insert(key,new QImage(small),int(small.sizeInBytes()));
    picture->setImage(std::move(doc.image));
    pages->setCurrentWidget(picture);
}
void Window::hideEvent(QHideEvent* event) {
    release();
    QWidget::hideEvent(event);
}
void Window::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh();
}
void Window::keyPressEvent(QKeyEvent* event) {
    if (selected>=0) {
        switch (event->key()) {
        case Qt::Key_Back: case Qt::Key_Escape: browse(); return;
        case Qt::Key_Left: select(selected-1); return;
        case Qt::Key_Right: select(selected+1); return;
        default: break;
        }
    }
    QWidget::keyPressEvent(event);
}
}
