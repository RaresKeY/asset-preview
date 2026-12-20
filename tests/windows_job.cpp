#include "windows_job.h"
#include <QCoreApplication>
#include <QThread>
#include <cstdio>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const auto self=app.applicationFilePath();
    if (app.arguments().contains("--leaf")) {
        QThread::sleep(20);
        return 0;
    }
    if (app.arguments().contains("--branch")) {
        QProcess leaf;
        leaf.start(self,QStringList{"--leaf"});
        if (!leaf.waitForStarted(5000)) return 1;
        std::printf("%lld\n",static_cast<long long>(leaf.processId()));
        std::fflush(stdout);
        return leaf.waitForFinished(25000)?0:2;
    }
    QProcess branch;
    if (!preview::WindowsJob::bind(branch)) return 3;
    branch.start(self,QStringList{"--branch"});
    if (!branch.waitForReadyRead(8000)) return 4;
    const auto id=branch.readLine().trimmed().toUInt();
    if (!id) return 5;
    const auto leaf=::OpenProcess(SYNCHRONIZE,FALSE,id);
    if (!leaf) return 6;
    const bool alive=::WaitForSingleObject(leaf,0)==WAIT_TIMEOUT;
    branch.kill();
    const bool stopped=branch.waitForFinished(5000) && ::WaitForSingleObject(leaf,5000)==WAIT_OBJECT_0;
    ::CloseHandle(leaf);
    return alive && stopped?0:7;
}
