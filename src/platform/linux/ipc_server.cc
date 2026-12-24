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
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMetaObject>
#ifndef Q_OS_WIN
#include <QSocketNotifier>
#endif
#include <QStandardPaths>
#include <QTimer>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace launchy {
namespace {

constexpr int kMaxActiveIpcClients = 16;
constexpr int kIpcIdleTimeoutMs = 2000;
constexpr qsizetype kMaxCommandBytes = 256;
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

std::wstring WindowsPipePath(const QString& sock_name) {
  return (QStringLiteral("\\\\.\\pipe\\") + sock_name).toStdWString();
}

struct UserPipeSecurity {
  SECURITY_DESCRIPTOR sd{};
  std::vector<BYTE> acl_buf;
  SECURITY_ATTRIBUTES sa{};
  bool valid = false;

  UserPipeSecurity() {
    HANDLE token = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token) ==
        FALSE) {
      return;
    }
    DWORD len = 0;
    ::GetTokenInformation(token, TokenUser, nullptr, 0, &len);
    std::vector<BYTE> user_buf(len);
    if (len == 0 ||
        ::GetTokenInformation(token, TokenUser, user_buf.data(), len, &len) ==
            FALSE) {
      ::CloseHandle(token);
      return;
    }
    ::CloseHandle(token);

    PSID sid = reinterpret_cast<const TOKEN_USER*>(user_buf.data())->User.Sid;
    if (!sid || ::IsValidSid(sid) == FALSE) {
      return;
    }
    const DWORD acl_size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) -
                           sizeof(DWORD) + ::GetLengthSid(sid);
    acl_buf.assign(acl_size, 0);
    PACL acl = reinterpret_cast<PACL>(acl_buf.data());
    if (::InitializeAcl(acl, acl_size, ACL_REVISION) == FALSE ||
        ::AddAccessAllowedAce(acl, ACL_REVISION,
                              GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                              sid) == FALSE ||
        ::InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION) ==
            FALSE ||
        ::SetSecurityDescriptorDacl(&sd, TRUE, acl, FALSE) == FALSE) {
      return;
    }
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;
    valid = true;
  }
};

bool WriteOverlappedAll(HANDLE pipe, HANDLE io_event, const char* data,
                        DWORD len) {
  OVERLAPPED ov{};
  ov.hEvent = io_event;
  ::ResetEvent(io_event);
  DWORD written = 0;
  if (::WriteFile(pipe, data, len, &written, &ov) != FALSE) {
    return written == len;
  }
  if (::GetLastError() != ERROR_IO_PENDING) {
    return false;
  }
  const DWORD w = ::WaitForSingleObject(io_event, 500);
  if (w != WAIT_OBJECT_0) {
    ::CancelIoEx(pipe, &ov);
    DWORD dummy = 0;
    ::GetOverlappedResult(pipe, &ov, &dummy, TRUE);
    return false;
  }
  return ::GetOverlappedResult(pipe, &ov, &written, TRUE) != FALSE &&
         written == len;
}

bool ReadOverlappedCommandLine(HANDLE pipe, HANDLE io_event, HANDLE stop_event,
                               const std::atomic<bool>& stopping,
                               QByteArray* line_out) {
  QByteArray buf;
  QElapsedTimer timer;
  timer.start();

  while (!stopping.load() && buf.size() <= kMaxCommandBytes) {
    const qint64 elapsed = timer.elapsed();
    if (elapsed >= kIpcIdleTimeoutMs) {
      return false;
    }
    const DWORD remaining_ms =
        static_cast<DWORD>(kIpcIdleTimeoutMs - elapsed);

    char chunk[128];
    OVERLAPPED ov{};
    ov.hEvent = io_event;
    ::ResetEvent(io_event);
    DWORD bytes_read = 0;
    BOOL ok = ::ReadFile(pipe, chunk, sizeof(chunk), &bytes_read, &ov);
    if (!ok) {
      const DWORD err = ::GetLastError();
      if (err != ERROR_IO_PENDING) {
        return false;
      }
      HANDLE wait_handles[2] = {stop_event, io_event};
      const DWORD w =
          ::WaitForMultipleObjects(2, wait_handles, FALSE, remaining_ms);
      if (w != WAIT_OBJECT_0 + 1) {
        ::CancelIoEx(pipe, &ov);
        DWORD dummy = 0;
        ::GetOverlappedResult(pipe, &ov, &dummy, TRUE);
        return false;
      }
      if (::GetOverlappedResult(pipe, &ov, &bytes_read, TRUE) == FALSE) {
        return false;
      }
    }
    if (bytes_read == 0) {
      return false;
    }
    const qsizetype take =
        std::min<qsizetype>(bytes_read, kMaxCommandBytes + 1 - buf.size());
    buf.append(chunk, take);

    const qsizetype nl = buf.indexOf('\n');
    if (nl >= 0) {
      if (nl > kMaxCommandBytes) {
        return false;
      }
      *line_out = buf.left(nl).trimmed();
      return true;
    }
    if (buf.size() > kMaxCommandBytes) {
      return false;
    }
  }
  return false;
}
#else
bool SendAllUnix(int fd, const char* data, size_t len, int timeout_ms,
                 QString* err_out) {
  QElapsedTimer timer;
  timer.start();
  size_t sent = 0;
  while (sent < len) {
    const ssize_t n =
        ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
    if (n > 0) {
      sent += static_cast<size_t>(n);
      continue;
    }
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      const qint64 elapsed = timer.elapsed();
      if (elapsed >= timeout_ms) {
        if (err_out) {
          *err_out = QStringLiteral("Timed out writing IPC command");
        }
        return false;
      }
      pollfd pfd{fd, POLLOUT, 0};
      const int pr =
          ::poll(&pfd, 1, static_cast<int>(timeout_ms - elapsed));
      if (pr <= 0) {
        if (err_out) {
          *err_out = QStringLiteral("Timed out writing IPC command");
        }
        return false;
      }
      continue;
    }
    if (err_out) {
      *err_out = QString("Failed to write IPC command (%1)")
                     .arg(QString::fromLocal8Bit(std::strerror(errno)));
    }
    return false;
  }
  return true;
}

class UnixClientSession final : public QObject {
 public:
  UnixClientSession(int fd, IpcServer* server,
                    QSet<QObject*>* active_clients)
      : QObject(server),
        fd_(fd),
        server_(server),
        active_clients_(active_clients) {
    notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this,
            &UnixClientSession::OnReadyRead);

    idle_timer_ = new QTimer(this);
    idle_timer_->setSingleShot(true);
    idle_timer_->setInterval(kIpcIdleTimeoutMs);
    connect(idle_timer_, &QTimer::timeout, this, &UnixClientSession::Close);
    idle_timer_->start();
  }

  ~UnixClientSession() override { CloseFdOnly(); }

 private:
  void CloseFdOnly() {
    if (notifier_) {
      notifier_->setEnabled(false);
    }
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }

  void Close() {
    if (closed_) return;
    closed_ = true;
    idle_timer_->stop();
    active_clients_->remove(this);
    CloseFdOnly();
    deleteLater();
  }

  void OnReadyRead() {
    if (closed_ || fd_ < 0) return;

    char tmp[260];
    while (buffer_.size() <= kMaxCommandBytes) {
      const qsizetype remaining = kMaxCommandBytes + 1 - buffer_.size();
      if (remaining <= 0) break;
      const ssize_t n =
          ::recv(fd_, tmp, static_cast<size_t>(remaining), 0);
      if (n > 0) {
        buffer_.append(tmp, static_cast<qsizetype>(n));
        if (buffer_.contains('\n') || buffer_.size() > kMaxCommandBytes) {
          break;
        }
        continue;
      }
      if (n == 0) {
        Close();
        return;
      }
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }
      Close();
      return;
    }

    const qsizetype nl = buffer_.indexOf('\n');
    if (nl < 0) {
      if (buffer_.size() > kMaxCommandBytes) {
        Close();
      }
      return;
    }
    if (nl > kMaxCommandBytes) {
      Close();
      return;
    }

    const QByteArray line = buffer_.left(nl).trimmed();
    if (line == "toggle") {
      constexpr char kOk[] = "ok\n";
      ::send(fd_, kOk, sizeof(kOk) - 1, MSG_NOSIGNAL);
      Close();
      emit server_->ToggleRequested();
    } else if (line == "quit") {
      constexpr char kOk[] = "ok\n";
      ::send(fd_, kOk, sizeof(kOk) - 1, MSG_NOSIGNAL);
      Close();
      emit server_->QuitRequested();
    } else if (line == "noop") {
      constexpr char kOk[] = "ok\n";
      ::send(fd_, kOk, sizeof(kOk) - 1, MSG_NOSIGNAL);
      Close();
    } else {
      constexpr char kUnknown[] = "unknown command\n";
      ::send(fd_, kUnknown, sizeof(kUnknown) - 1, MSG_NOSIGNAL);
      Close();
    }
  }

  int fd_ = -1;
  IpcServer* server_ = nullptr;
  QSet<QObject*>* active_clients_ = nullptr;
  QSocketNotifier* notifier_ = nullptr;
  QTimer* idle_timer_ = nullptr;
  QByteArray buffer_;
  bool closed_ = false;
};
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

#ifdef Q_OS_WIN
  const std::wstring pipe_path = WindowsPipePath(sock_path);
  HANDLE pipe = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 2; ++attempt) {
    pipe = ::CreateFileW(pipe_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                         nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
      break;
    }
    if (::GetLastError() == ERROR_PIPE_BUSY && attempt == 0) {
      ::WaitNamedPipeW(pipe_path.c_str(), 1000);
      continue;
    }
    break;
  }
  if (pipe == INVALID_HANDLE_VALUE) {
    if (error_out) {
      *error_out = QString("Failed to connect to Launchy daemon at %1 (err=%2)")
                       .arg(sock_path)
                       .arg(static_cast<qulonglong>(::GetLastError()));
    }
    return false;
  }

  std::string payload(command);
  payload.push_back('\n');
  DWORD total_written = 0;
  while (total_written < payload.size()) {
    DWORD chunk_written = 0;
    if (::WriteFile(pipe, payload.data() + total_written,
                    static_cast<DWORD>(payload.size() - total_written),
                    &chunk_written, nullptr) == FALSE) {
      if (error_out) {
        *error_out = QString("Failed to write IPC command (err=%1)")
                         .arg(static_cast<qulonglong>(::GetLastError()));
      }
      ::CloseHandle(pipe);
      return false;
    }
    total_written += chunk_written;
  }

  QByteArray response;
  char rbuf[128];
  while (!response.contains('\n') && response.size() < kMaxIpcResponseBytes) {
    DWORD bytes_read = 0;
    const DWORD to_read = static_cast<DWORD>(
        std::min<qsizetype>(sizeof(rbuf), kMaxIpcResponseBytes - response.size()));
    if (::ReadFile(pipe, rbuf, to_read, &bytes_read, nullptr) == FALSE ||
        bytes_read == 0) {
      break;
    }
    response.append(rbuf, static_cast<qsizetype>(bytes_read));
  }
  ::CloseHandle(pipe);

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
#else
  const QByteArray sock_bytes = QFile::encodeName(sock_path);
  sockaddr_un addr{};
  if (static_cast<size_t>(sock_bytes.size()) >= sizeof(addr.sun_path)) {
    if (error_out) {
      *error_out = QStringLiteral("IPC socket path exceeds sun_path limit");
    }
    return false;
  }

  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    if (error_out) {
      *error_out = QString("Failed to create IPC socket (%1)")
                       .arg(QString::fromLocal8Bit(std::strerror(errno)));
    }
    return false;
  }

  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, sock_bytes.constData(),
              static_cast<size_t>(sock_bytes.size()) + 1);

  if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) <
      0) {
    if (errno == EINPROGRESS) {
      pollfd pfd{fd, POLLOUT, 0};
      const int pr = ::poll(&pfd, 1, 1000);
      int so_err = 0;
      socklen_t so_len = sizeof(so_err);
      if (pr <= 0 ||
          ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &so_len) != 0 ||
          so_err != 0) {
        if (error_out) {
          *error_out = QString("Failed to connect to Launchy daemon at %1")
                           .arg(sock_path);
        }
        ::close(fd);
        return false;
      }
    } else {
      if (error_out) {
        *error_out = QString("Failed to connect to Launchy daemon at %1 (%2)")
                         .arg(sock_path,
                              QString::fromLocal8Bit(std::strerror(errno)));
      }
      ::close(fd);
      return false;
    }
  }

  std::string payload(command);
  payload.push_back('\n');
  if (!SendAllUnix(fd, payload.data(), payload.size(), 500, error_out)) {
    ::close(fd);
    return false;
  }

  QByteArray response;
  QElapsedTimer timer;
  timer.start();
  char rbuf[128];
  while (!response.contains('\n') && response.size() < kMaxIpcResponseBytes) {
    const qint64 elapsed = timer.elapsed();
    if (elapsed >= 500) break;
    pollfd pfd{fd, POLLIN, 0};
    const int pr = ::poll(&pfd, 1, static_cast<int>(500 - elapsed));
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) break;
    const qsizetype to_read = std::min<qsizetype>(
        sizeof(rbuf), kMaxIpcResponseBytes - response.size());
    const ssize_t n = ::recv(fd, rbuf, static_cast<size_t>(to_read), 0);
    if (n > 0) {
      response.append(rbuf, static_cast<qsizetype>(n));
    } else if (n < 0 && (errno == EINTR || errno == EAGAIN ||
                         errno == EWOULDBLOCK)) {
      continue;
    } else {
      break;
    }
  }
  ::close(fd);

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
#endif
}

IpcServer::IpcServer(QObject* parent) : QObject(parent) {}

IpcServer::~IpcServer() { Stop(); }

bool IpcServer::Start(QString* error_out) {
  Stop();

  const QString sock_path = IpcSocketName();
  if (sock_path.isEmpty()) {
    if (error_out) {
      *error_out =
          QStringLiteral("Unsafe or unavailable Launchy IPC runtime directory");
    }
    return false;
  }

#ifdef Q_OS_WIN
  UserPipeSecurity sec;
  const std::wstring pipe_path = WindowsPipePath(sock_path);
  HANDLE pipe = ::CreateNamedPipeW(
      pipe_path.c_str(),
      PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 512, 512, 1000,
      sec.valid ? &sec.sa : nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    if (error_out) {
      *error_out = QString("CreateNamedPipeW failed (err=%1)")
                       .arg(static_cast<qulonglong>(::GetLastError()));
    }
    return false;
  }

  HANDLE stop_ev = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!stop_ev) {
    if (error_out) {
      *error_out = QString("CreateEventW failed (err=%1)")
                       .arg(static_cast<qulonglong>(::GetLastError()));
    }
    ::CloseHandle(pipe);
    return false;
  }

  pipe_handle_ = pipe;
  stop_event_ = stop_ev;
  stopping_.store(false);
  worker_thread_ = std::thread(&IpcServer::WorkerLoop, this);
  std::fprintf(stderr, "[ipc] listening on \\\\.\\pipe\\%s\n",
               qPrintable(sock_path));
  return true;
#else
  const QByteArray sock_bytes = QFile::encodeName(sock_path);
  sockaddr_un addr{};
  if (static_cast<size_t>(sock_bytes.size()) >= sizeof(addr.sun_path)) {
    if (error_out) {
      *error_out = QStringLiteral("IPC socket path exceeds sun_path limit");
    }
    return false;
  }

  struct stat sock_st {};
  if (::lstat(sock_bytes.constData(), &sock_st) == 0) {
    if (S_ISLNK(sock_st.st_mode)) {
      if (error_out) {
        *error_out =
            QStringLiteral("Refusing to remove symlinked IPC socket");
      }
      return false;
    }
    ::unlink(sock_bytes.constData());
  }

  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    if (error_out) {
      *error_out = QString::fromLocal8Bit(std::strerror(errno));
    }
    return false;
  }

  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, sock_bytes.constData(),
              static_cast<size_t>(sock_bytes.size()) + 1);

  if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
    if (error_out) {
      *error_out = QString::fromLocal8Bit(std::strerror(errno));
    }
    ::close(fd);
    return false;
  }
  ::chmod(sock_bytes.constData(), 0600);
  if (::listen(fd, 32) != 0) {
    if (error_out) {
      *error_out = QString::fromLocal8Bit(std::strerror(errno));
    }
    ::close(fd);
    ::unlink(sock_bytes.constData());
    return false;
  }

  server_fd_ = fd;
  listen_path_ = sock_path;
  accept_notifier_ = new QSocketNotifier(server_fd_, QSocketNotifier::Read, this);
  connect(accept_notifier_, &QSocketNotifier::activated, this,
          &IpcServer::OnNewConnection);
  std::fprintf(stderr, "[ipc] listening on %s\n", qPrintable(sock_path));
  return true;
#endif
}

void IpcServer::Stop() {
#ifdef Q_OS_WIN
  stopping_.store(true);
  if (stop_event_) {
    ::SetEvent(static_cast<HANDLE>(stop_event_));
  }
  if (worker_thread_.joinable()) {
    worker_thread_.join();
  }
  if (pipe_handle_) {
    ::CloseHandle(static_cast<HANDLE>(pipe_handle_));
    pipe_handle_ = nullptr;
  }
  if (stop_event_) {
    ::CloseHandle(static_cast<HANDLE>(stop_event_));
    stop_event_ = nullptr;
  }
#else
  if (accept_notifier_) {
    accept_notifier_->setEnabled(false);
    delete accept_notifier_;
    accept_notifier_ = nullptr;
  }
  const QList<QObject*> clients = active_clients_.values();
  active_clients_.clear();
  for (QObject* c : clients) {
    delete c;
  }
  if (server_fd_ >= 0) {
    ::close(server_fd_);
    server_fd_ = -1;
  }
  if (!listen_path_.isEmpty()) {
    const QByteArray sock_bytes = QFile::encodeName(listen_path_);
    ::unlink(sock_bytes.constData());
    listen_path_.clear();
  }
#endif
}

#ifdef Q_OS_WIN
void IpcServer::WorkerLoop() {
  HANDLE pipe = static_cast<HANDLE>(pipe_handle_);
  HANDLE stop_ev = static_cast<HANDLE>(stop_event_);
  HANDLE io_ev = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!io_ev) {
    return;
  }

  while (!stopping_.load()) {
    OVERLAPPED ov{};
    ov.hEvent = io_ev;
    ::ResetEvent(io_ev);
    const BOOL connected = ::ConnectNamedPipe(pipe, &ov);
    if (!connected) {
      const DWORD err = ::GetLastError();
      if (err == ERROR_IO_PENDING) {
        HANDLE wait_handles[2] = {stop_ev, io_ev};
        const DWORD w =
            ::WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
        if (w != WAIT_OBJECT_0 + 1 || stopping_.load()) {
          ::CancelIoEx(pipe, &ov);
          DWORD dummy = 0;
          ::GetOverlappedResult(pipe, &ov, &dummy, TRUE);
          break;
        }
        DWORD dummy = 0;
        if (::GetOverlappedResult(pipe, &ov, &dummy, TRUE) == FALSE) {
          if (stopping_.load()) break;
          ::DisconnectNamedPipe(pipe);
          continue;
        }
      } else if (err != ERROR_PIPE_CONNECTED) {
        if (stopping_.load()) break;
        ::Sleep(10);
        continue;
      }
    }

    QByteArray line;
    if (ReadOverlappedCommandLine(pipe, io_ev, stop_ev, stopping_, &line)) {
      if (line == "toggle") {
        constexpr char kOk[] = "ok\n";
        WriteOverlappedAll(pipe, io_ev, kOk, sizeof(kOk) - 1);
        QMetaObject::invokeMethod(this, &IpcServer::ToggleRequested,
                                  Qt::QueuedConnection);
      } else if (line == "quit") {
        constexpr char kOk[] = "ok\n";
        WriteOverlappedAll(pipe, io_ev, kOk, sizeof(kOk) - 1);
        QMetaObject::invokeMethod(this, &IpcServer::QuitRequested,
                                  Qt::QueuedConnection);
      } else if (line == "noop") {
        constexpr char kOk[] = "ok\n";
        WriteOverlappedAll(pipe, io_ev, kOk, sizeof(kOk) - 1);
      } else {
        constexpr char kUnknown[] = "unknown command\n";
        WriteOverlappedAll(pipe, io_ev, kUnknown, sizeof(kUnknown) - 1);
      }
      ::FlushFileBuffers(pipe);
    }
    ::DisconnectNamedPipe(pipe);
  }

  ::CloseHandle(io_ev);
}
#else
void IpcServer::OnNewConnection() {
  if (server_fd_ < 0) return;

  while (true) {
    const int cfd =
        ::accept4(server_fd_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (cfd < 0) {
      if (errno == EINTR) continue;
      break;
    }

    if (active_clients_.size() >= kMaxActiveIpcClients) {
      ::close(cfd);
      continue;
    }

    struct ucred cred {};
    socklen_t cred_len = sizeof(cred);
    if (::getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) != 0 ||
        cred_len != sizeof(cred) || cred.uid != ::getuid()) {
      ::close(cfd);
      continue;
    }

    auto* session = new UnixClientSession(cfd, this, &active_clients_);
    active_clients_.insert(session);
  }
}
#endif

}  // namespace launchy
