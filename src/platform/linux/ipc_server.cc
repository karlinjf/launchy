#include "platform/linux/ipc_server.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <QDir>
#include <QFile>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace launchy {
namespace {

constexpr int kMaxActiveIpcClients = 16;
constexpr int kIpcIdleTimeoutMs = 2000;
constexpr qsizetype kMaxIpcResponseBytes = 256;

#ifdef Q_OS_WIN
QString CurrentProcessUserSidString() {
  HANDLE token = nullptr;
  if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE) {
    return {};
  }
  DWORD len = 0;
  ::GetTokenInformation(token, TokenUser, nullptr, 0, &len);
  if (len == 0) {
    ::CloseHandle(token);
    return {};
  }
  std::vector<BYTE> buf(len);
  if (::GetTokenInformation(token, TokenUser, buf.data(), len, &len) == FALSE) {
    ::CloseHandle(token);
    return {};
  }
  ::CloseHandle(token);

  const auto* token_user = reinterpret_cast<const TOKEN_USER*>(buf.data());
  PSID sid = token_user->User.Sid;
  if (!sid || ::IsValidSid(sid) == FALSE) {
    return {};
  }
  const PSID_IDENTIFIER_AUTHORITY auth = ::GetSidIdentifierAuthority(sid);
  const PUCHAR sub_count_ptr = ::GetSidSubAuthorityCount(sid);
  if (!auth || !sub_count_ptr) {
    return {};
  }
  const UCHAR sub_count = *sub_count_ptr;
  uint64_t auth_val = 0;
  for (int i = 0; i < 6; ++i) {
    auth_val = (auth_val << 8) | auth->Value[i];
  }
  QString out = (auth_val > 0xFFFFFFFFULL)
                    ? QStringLiteral("S-1-0x%1").arg(auth_val, 0, 16)
                    : QStringLiteral("S-1-%1").arg(auth_val);
  for (UCHAR i = 0; i < sub_count; ++i) {
    const PDWORD sub = ::GetSidSubAuthority(sid, i);
    if (!sub) return {};
    out.append(u'-');
    out.append(QString::number(static_cast<qulonglong>(*sub)));
  }
  return out;
}
#endif

}  // namespace

QString IpcSocketName() {
#ifdef Q_OS_WIN
  QString sid = CurrentProcessUserSidString();
  if (sid.isEmpty()) {
    sid = QStringLiteral("default");
  }
  DWORD session_id = 0;
  if (::ProcessIdToSessionId(::GetCurrentProcessId(), &session_id) == FALSE) {
    session_id = 0;
  }
  return QStringLiteral("launchy_ipc_%1_s%2")
      .arg(sid)
      .arg(static_cast<qulonglong>(session_id));
#else
  QString runtime =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (runtime.isEmpty()) {
    const QString priv_dir = QStringLiteral("/tmp/launchy-runtime-%1")
                                 .arg(static_cast<qulonglong>(::getuid()));
    const QByteArray dir_bytes = QFile::encodeName(priv_dir);
    if (::mkdir(dir_bytes.constData(), 0700) != 0 && errno != EEXIST) {
      return {};
    }
    struct stat st {};
    if (::lstat(dir_bytes.constData(), &st) != 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != ::getuid()) {
      return {};
    }
    if ((st.st_mode & 0777) != 0700 &&
        ::chmod(dir_bytes.constData(), 0700) != 0) {
      return {};
    }
    return priv_dir + QStringLiteral("/launchy.sock");
  }
  return runtime + QStringLiteral("/launchy.sock");
#endif
}

bool SendIpcCommand(std::string_view command, QString* error_out) {
  const QString sock_path = IpcSocketName();
  if (sock_path.isEmpty()) {
    if (error_out) {
      *error_out =
          QStringLiteral("Unsafe or unavailable Launchy IPC runtime directory");
    }
    return false;
  }

  QLocalSocket sock;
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
  if (sock.bytesAvailable() > 0 && response.size() < kMaxIpcResponseBytes) {
    response.append(sock.read(kMaxIpcResponseBytes - response.size()));
  }
  while (!response.contains('\n') && response.size() < kMaxIpcResponseBytes &&
         sock.waitForReadyRead(500)) {
    response.append(sock.read(kMaxIpcResponseBytes - response.size()));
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
  if (sock_path.isEmpty()) {
    if (error_out) {
      *error_out =
          QStringLiteral("Unsafe or unavailable Launchy IPC runtime directory");
    }
    return false;
  }
#ifndef Q_OS_WIN
  struct stat sock_st {};
  const QByteArray sock_bytes = QFile::encodeName(sock_path);
  if (::lstat(sock_bytes.constData(), &sock_st) == 0) {
    if (S_ISLNK(sock_st.st_mode)) {
      if (error_out) {
        *error_out =
            QStringLiteral("Refusing to remove symlinked IPC socket");
      }
      return false;
    }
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
    if (active_clients_.size() >= kMaxActiveIpcClients) {
      client->abort();
      client->deleteLater();
      continue;
    }
#ifndef Q_OS_WIN
    const qintptr fd = client->socketDescriptor();
    struct ucred cred {};
    socklen_t cred_len = sizeof(cred);
    if (fd < 0 ||
        ::getsockopt(static_cast<int>(fd), SOL_SOCKET, SO_PEERCRED, &cred,
                     &cred_len) != 0 ||
        cred_len != sizeof(cred) || cred.uid != ::getuid()) {
      client->abort();
      client->deleteLater();
      continue;
    }
#endif

    active_clients_.insert(client);
    connect(client, &QLocalSocket::disconnected, this, [this, client]() {
      active_clients_.remove(client);
      client->deleteLater();
    });
    connect(client, &QObject::destroyed, this,
            [this, client]() { active_clients_.remove(client); });

    auto* idle_timer = new QTimer(client);
    idle_timer->setSingleShot(true);
    idle_timer->setInterval(kIpcIdleTimeoutMs);
    connect(idle_timer, &QTimer::timeout, client, [client]() {
      client->abort();
    });
    idle_timer->start();

    auto buffer = std::make_shared<QByteArray>();
    auto conn = std::make_shared<QMetaObject::Connection>();
    *conn = connect(
        client, &QLocalSocket::readyRead, this,
        [this, client, buffer, idle_timer, conn]() {
          constexpr qsizetype kMaxCommandBytes = 256;
          const qsizetype remaining = kMaxCommandBytes + 1 - buffer->size();
          if (remaining > 0) {
            buffer->append(client->read(remaining));
          }
          const qsizetype nl = buffer->indexOf('\n');
          if (nl < 0) {
            if (buffer->size() > kMaxCommandBytes) {
              idle_timer->stop();
              QObject::disconnect(*conn);
              client->abort();
            }
            return;
          }
          idle_timer->stop();
          QObject::disconnect(*conn);
          if (nl > kMaxCommandBytes) {
            client->abort();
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
  }
}

}  // namespace launchy
