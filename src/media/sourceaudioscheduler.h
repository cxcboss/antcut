#pragma once
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QThread>
#include <QWaitCondition>
#include <functional>
#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#include <mach/mach.h>
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SourceAudioScheduler {
// At most two 4-thread ASR cohorts. Never allow additional cohorts when local
// memory is unknown or scarce. Capacity is recomputed before admission.
inline int capacity() {
    if(QThread::idealThreadCount()<12)return 1;
    quint64 total=0,available=0;
#ifdef Q_OS_MACOS
    size_t size=sizeof(total);
    if(sysctlbyname("hw.memsize",&total,&size,nullptr,0)!=0)return 1;
    vm_statistics64_data_t stat{};
    mach_msg_type_number_t count=HOST_VM_INFO64_COUNT;
    vm_size_t page=0;
    const auto host=mach_host_self();
    if(host_page_size(host,&page)==KERN_SUCCESS &&
       host_statistics64(host,HOST_VM_INFO64,reinterpret_cast<host_info64_t>(&stat),&count)==KERN_SUCCESS)
        available=(quint64(stat.free_count)+stat.inactive_count)*page;
    mach_port_deallocate(mach_task_self(),host);
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX mem{};
    mem.dwLength=sizeof(mem);
    if(GlobalMemoryStatusEx(&mem)){total=mem.ullTotalPhys;available=mem.ullAvailPhys;}
#endif
    return total>=(quint64(16)<<30)&&available>=(quint64(4)<<30)?2:1;
}
class Gate {
    QMutex mutex;
    QWaitCondition changed;
    QQueue<quint64> queue;
    quint64 next=0;
    int running=0;
public:
    bool enter(const std::function<bool()> &cancelled,const std::function<int()> &limit=capacity) {
        QMutexLocker lock(&mutex);
        const auto ticket=++next;
        queue.enqueue(ticket);
        for(;;) {
            if(cancelled&&cancelled()) {
                queue.removeOne(ticket);
                changed.wakeAll();
                return false;
            }
            if(queue.head()==ticket&&running<qBound(1,limit(),2)) {
                queue.dequeue();++running;changed.wakeAll();return true;
            }
            changed.wait(&mutex,50);
        }
    }
    void leave() {
        QMutexLocker lock(&mutex);
        Q_ASSERT(running>0);
        --running;changed.wakeAll();
    }
};
inline Gate &gate(){static Gate shared;return shared;}
class Admission {
    bool entered=false;
public:
    Admission(bool enabled,const std::function<bool()> &cancelled) {
        if(enabled)entered=gate().enter(cancelled);
    }
    ~Admission(){if(entered)gate().leave();}
    Admission(const Admission&)=delete;
    Admission&operator=(const Admission&)=delete;
    bool allowed(bool enabled)const{return !enabled||entered;}
};
}
