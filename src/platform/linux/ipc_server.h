#ifndef LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_
#define LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_

#include <QObject>
#include <QSet>
#include <QString>
#include <atomic>
#include <string_view>
#include <thread>

#ifndef Q_OS_WIN
class QSocketNotifier;
#endif

namespace launchy {

QString IpcSocketName();

// Sends a single-line command ("toggle" or "quit") to a running daemon.
// Returns true if the daemon received and acknowledged it.
bool SendIpcCommand(std::string_view command, QString* error_out = nullptr);

class IpcServer : public QObject {
  Q_OBJECT

 public:
  explicit IpcServer(QObject* parent = nullptr);
  ~IpcServer() override;

  bool Start(QString* error_out = nullptr);
  void Stop();

 signals:
  void ToggleRequested();
  void QuitRequested();

#ifndef Q_OS_WIN
 private slots:
  void OnNewConnection();
#endif

 private:
#ifdef Q_OS_WIN
  void WorkerLoop();

  void* pipe_handle_ = nullptr;
  void* stop_event_ = nullptr;
  std::thread worker_thread_;
  std::atomic<bool> stopping_{false};
#else
  int server_fd_ = -1;
  QString listen_path_;
  QSocketNotifier* accept_notifier_ = nullptr;
  QSet<QObject*> active_clients_;
#endif
};

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_
