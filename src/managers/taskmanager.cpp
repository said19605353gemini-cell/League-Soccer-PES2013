#include "taskmanager.hpp"

#include "base/log.hpp"
#include "framework/workerthread.hpp"

namespace blunted {

template <>
TaskManager* Singleton<TaskManager>::singleton = 0;

TaskManager::TaskManager() {}

TaskManager::~TaskManager() {}

void TaskManager::Initialize() {
  int numthreads = std::thread::hardware_concurrency();
  if (numthreads < 3)
    numthreads = 3;  // todo: make minimum configurable
  for (int i = 0; i < numthreads; i++) {
    WorkerThread* worker = new WorkerThread(i);
    pool.push_back(worker);
    worker->Run();
  }
}

void TaskManager::EmptyQueue() {
  // Drain worker queue promptly on multi-core mobile/desktop CPUs.
  while (workQueue.GetPending() > 0) {
#ifdef GF_ANDROID_LITE
    std::this_thread::yield();
#else
    EnvironmentManager::GetInstance().Pause_ms(1);
#endif
  }
}

void TaskManager::Exit() {
  EmptyQueue();

  // gracefully shutdown threads
  const int poolSize = static_cast<int>(pool.size());
  for (int i = 0; i < poolSize; i++) {
    boost::intrusive_ptr<Message_Shutdown> shutdown(new Message_Shutdown());
    workQueue.PushMessage(shutdown);
    // printf("waiting for wait\n");
    shutdown->Wait();
    // printf("ready waiting\n");
  }

  // then STRIKE THEM DOWN WITH FURIOUS ANGER
  for (int i = 0; i < poolSize; i++) {
    pool.at(i)->Join();
    // raAAAH!!
    delete pool.at(i);
  }

  pool.clear();

  if (workQueue.GetPending() > 0)
    Log(e_FatalError, "TaskManager", "Exit",
        std::to_string(workQueue.GetPending()) + " messages left on quit!");
}

int TaskManager::GetWorkerThreadCount() {
  return static_cast<int>(pool.size());
}

e_ThreadState TaskManager::GetWorkerThreadState(int workerThreadIndex) {
  return pool.at(workerThreadIndex)->GetState();
}

void TaskManager::GetFullWorkerThreadState(int workerThreadIndex, e_ThreadState& state,
                                           std::string& commandName) {
  pool.at(workerThreadIndex)->GetWorkerState(state, commandName);
}

void TaskManager::EnqueueWork(boost::intrusive_ptr<Command> message, bool notify) {  // ATOMIC
  if (pool.size() > 0) {
#ifdef GF_ANDROID_LITE
    constexpr int kMaxPendingWork = 256;
#else
    constexpr int kMaxPendingWork = 50;
#endif
    if (workQueue.GetPending() > kMaxPendingWork) {
      Log(e_Warning, "TaskManager", "EnqueueWork", "Too much work to do! Waiting for worker queue...");
      while (workQueue.GetPending() > 0) {
#ifdef GF_ANDROID_LITE
        std::this_thread::yield();
#else
        EnvironmentManager::GetInstance().Pause_ms(1);
#endif
      }
    }
    workQueue.PushMessage(message, notify);
  } else {
    message->Handle(this);
    message.reset();
  }
}

// todo: won't work optimally with multiple threads notifying
void TaskManager::NotifyWorkers(e_NotificationSubject notificationSubject) {
  workQueue.NotifyWaiting(notificationSubject);
}

boost::intrusive_ptr<Command> TaskManager::WaitForWork() {  // ATOMIC
  return workQueue.WaitForMessage();
}

}  // namespace blunted
