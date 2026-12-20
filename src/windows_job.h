#pragma once

#ifdef _WIN32
#include <QProcess>
#include <windows.h>
#include <memory>

namespace preview {
// Assign the job at process creation. Assigning an already running process
// leaves a window in which a fast generator can create unowned descendants.
class WindowsJob final {
    HANDLE job=nullptr;
    STARTUPINFOEXW info{};
    std::unique_ptr<unsigned char[]> storage;
    bool initialized=false;

    bool prepare() {
        job=::CreateJobObjectW(nullptr,nullptr);
        if (!job) return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!::SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
            return false;
        SIZE_T bytes=0;
        ::InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        if (!bytes) return false;
        storage=std::make_unique<unsigned char[]>(bytes);
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
        initialized=::InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&bytes);
        return initialized && ::UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                                          &job,sizeof(job),nullptr,nullptr);
    }
    void close() {
        if (job) ::CloseHandle(job);
        job=nullptr;
    }
public:
    ~WindowsJob() {
        if (initialized) ::DeleteProcThreadAttributeList(info.lpAttributeList);
        close();
    }

    // Each owner creates a fresh QProcess per run. Its modifier owns the job
    // through creation and teardown, including a failed launch.
    static bool bind(QProcess& process) {
        const auto owner=std::make_shared<WindowsJob>();
        if (!owner->prepare()) return false;
        process.setCreateProcessArgumentsModifier([owner](QProcess::CreateProcessArguments* args) {
            owner->info.StartupInfo=*args->startupInfo;
            owner->info.StartupInfo.cb=sizeof(STARTUPINFOEXW);
            args->startupInfo=&owner->info.StartupInfo;
            args->flags|=EXTENDED_STARTUPINFO_PRESENT;
        });
        QObject::connect(&process,&QProcess::finished,&process,[owner] { owner->close(); });
        return true;
    }
};
}
#endif
