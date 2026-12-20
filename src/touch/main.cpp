#include "window.h"
#include "theme.h"
#include <QDir>
#include <QStyleHints>

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setApplicationName("Asset Preview");
    app.setOrganizationName("Asset Preview");
    const bool dark=app.palette().window().color().lightness()<128;
    Theme::apply(dark?"dark":"light");
#if QT_VERSION >= QT_VERSION_CHECK(6,5,0)
    QObject::connect(app.styleHints(),&QStyleHints::colorSchemeChanged,&app,[](Qt::ColorScheme scheme) {
        Theme::apply(scheme==Qt::ColorScheme::Dark?"dark":"light");
    });
#endif
    touch::Window window;
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
    window.showMaximized();
#else
    QList<QUrl> files;
    for (const auto& path:app.arguments().mid(1))
        files.append(QUrl::fromLocalFile(QDir::current().absoluteFilePath(path)));
    window.open(files);
    window.show();
#endif
    return app.exec();
}
