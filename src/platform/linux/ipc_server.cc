#include "platform/linux/ipc_server.h"

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

#include <QDir>
#include <QFile>
#include <QLocalSocket>
#include <QStandardPaths>
#include <cstdio>
#include <memory>

namespace launchy {

QString IpcSocketName() {
#ifdef Q_OS_WIN
  return QStringLiteral("launchy_ipc");
#else
  QString runtime =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (runtime.isEmpty()) {
    return QDir::tempPath() + QString("/launchy-%1.sock")
                                  .arg(static_cast<qulonglong>(::getuid()));
  }
  return runtime + "/launchy.sock";
#endif
}

bool SendIpcCommand(std::string_view command, QString* error_out) {
  QLocalSocket sock;
  const QString sock_path = IpcSocketName();
  sock.connectToServer(sock_path);
  if (!sock.waitForConnected(1000)) {
    if (error_out) {
      *error_out = QString("Failed to connect to Launchy daemon at %1 (%2)")
                       .arg(sock_path, sock.errorString());
    }
    return false;
  }

  QByteArray payload(command.data(), static_cast<qsizetype>(command.size()));
  payload.append('\n');
  if (sock.write(payload) != payload.size()) {
    if (error_out) {
      *error_out =
          QString("Failed to write IPC command (%1)").arg(sock.errorString());
    }
    return false;
  }
  sock.flush();
  if (sock.bytesToWrite() > 0 && !sock.waitForBytesWritten(500)) {
    if (error_out) {
      *error_out =
          QString("Timed out writing IPC command (%1)").arg(sock.errorString());
    }
    return false;
  }

  QByteArray response;
  if (sock.bytesAvailable() > 0) {
    response.append(sock.readAll());
  }
  while (!response.contains('\n') && response.size() < 256 &&
         sock.waitForReadyRead(500)) {
    response.append(sock.readAll());
  }
  sock.disconnectFromServer();

  const QByteArray trimmed = response.trimmed();
  if (trimmed != "ok") {
    if (error_out) {
      *error_out = trimmed.isEmpty()
                       ? QStringLiteral("No response from Launchy daemon")
                       : QString("IPC command failed: %1")
                             .arg(QString::fromUtf8(trimmed));
    }
    return false;
  }
  return true;
}

IpcServer::IpcServer(QObject* parent) : QObject(parent) {
  connect(&server_, &QLocalServer::newConnection, this,
          &IpcServer::OnNewConnection);
}

bool IpcServer::Start(QString* error_out) {
  const QString sock_path = IpcSocketName();
#ifndef Q_OS_WIN
  if (QFile::exists(sock_path)) {
    QLocalServer::removeServer(sock_path);
  }
#endif
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  if (!server_.listen(sock_path)) {
    if (error_out) {
      *error_out = server_.errorString();
    }
    return false;
  }
  std::fprintf(stderr, "[ipc] listening on %s\n", qPrintable(sock_path));
  return true;
}

void IpcServer::Stop() {
  if (server_.isListening()) {
    server_.close();
  }
}

void IpcServer::OnNewConnection() {
  while (QLocalSocket* client = server_.nextPendingConnection()) {
    auto buffer = std::make_shared<QByteArray>();
    connect(client, &QLocalSocket::readyRead, this, [this, client, buffer]() {
      constexpr qsizetype kMaxCommandBytes = 256;
      const qsizetype remaining = kMaxCommandBytes + 1 - buffer->size();
      if (remaining > 0) {
        buffer->append(client->read(remaining));
      }
      const qsizetype nl = buffer->indexOf('\n');
      if (nl < 0) {
        if (buffer->size() > kMaxCommandBytes) {
          client->disconnectFromServer();
        }
        return;
      }
      if (nl > kMaxCommandBytes) {
        client->disconnectFromServer();
        return;
      }

      const QByteArray line = buffer->left(nl).trimmed();
      if (line == "toggle") {
        client->write("ok\n");
        client->flush();
        emit ToggleRequested();
      } else if (line == "quit") {
        client->write("ok\n");
        client->flush();
        client->disconnectFromServer();
        emit QuitRequested();
        return;
      } else if (line == "noop") {
        client->write("ok\n");
        client->flush();
      } else {
        client->write("unknown command\n");
        client->flush();
      }
      client->disconnectFromServer();
    });
    connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
  }
}

}  // namespace launchy
