#include "watch_paths.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

int main(int argc, char** argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir library;
    if (!library.isValid()) return 1;
    const auto subdir=library.filePath(QString::fromUtf8("scènes 42"));
    const auto file=subdir+"/take.txt";
    const QSet<QString> empty;
    preview::WatchPaths waiting(empty,empty);
    waiting.add(file);
    waiting.add(file);
    if (!waiting.files.isEmpty() || waiting.directories!=QSet<QString>{library.path()}) return 2;
    if (!QDir().mkdir(subdir) || !QFile(file).open(QFile::WriteOnly)) return 3;
    preview::WatchPaths ready(empty,waiting.directories);
    ready.add(file);
    if (ready.files!=QSet<QString>{file} || ready.directories!=QSet<QString>{subdir}) return 4;
    preview::WatchPaths again(ready.files,ready.directories);
    again.add(file);
    again.add(file);
    if (again.files!=ready.files || again.directories!=ready.directories) return 5;
    if (!QFile::remove(file)) return 6;
    preview::WatchPaths removed(empty,ready.directories);
    removed.add(file);
    if (!removed.files.isEmpty() || removed.directories!=ready.directories) return 7;
#ifdef Q_OS_WIN
    // Exercise a volume root even on machines without disconnected drives.
    for (int drive='Z'; drive>='D'; --drive) {
        const auto root=QString(QChar::fromLatin1(char(drive)))+":/";
        if (!QFileInfo::exists(root)) {
            preview::WatchPaths unavailable(empty,empty);
            unavailable.add(root+"missing/file.txt");
            if (!unavailable.directories.isEmpty()) return 8;
            break;
        }
    }
#endif
}
