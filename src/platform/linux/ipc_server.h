#ifndef LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_
#define LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_

#include <QLocalServer>
#include <QObject>
#include <QSet>
#include <QString>
#include <string_view>

class QLocalSocket;

namespace launchy {

QString IpcSocketName();

// Sends a single-line command ("toggle" or "quit") to a running daemon.
// Returns true if the daemon received and acknowledged it.
bool SendIpcCommand(std::string_view command, QString* error_out = nullptr);

class IpcServer : public QObject {
  Q_OBJECT

 public:
  explicit IpcServer(QObject* parent = nullptr);

  bool Start(QString* error_out = nullptr);
  void Stop();

 signals:
  void ToggleRequested();
  void QuitRequested();

 private slots:
  void OnNewConnection();

 private:
  QLocalServer server_;
  QSet<QLocalSocket*> active_clients_;
};

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_LINUX_IPC_SERVER_H_
