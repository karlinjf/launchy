#include "platform/linux/ipc_server.h"

#include <gtest/gtest.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace launchy {
namespace {

class ScopedEnvVar {
 public:
  ScopedEnvVar(const char* name, const QString& val)
      : name_(name),
        had_prev_(qEnvironmentVariableIsSet(name)),
        prev_(qEnvironmentVariable(name)) {
    qputenv(name_, val.toUtf8());
  }
  ~ScopedEnvVar() {
    if (had_prev_) {
      qputenv(name_, prev_.toUtf8());
    } else {
      qunsetenv(name_);
    }
  }

 private:
  const char* name_;
  bool had_prev_;
  QString prev_;
};

class ScopedUnixSocket {
 public:
  ScopedUnixSocket() = default;
  ~ScopedUnixSocket() { Reset(); }
  ScopedUnixSocket(const ScopedUnixSocket&) = delete;
  ScopedUnixSocket& operator=(const ScopedUnixSocket&) = delete;

  bool Connect(const QString& path) {
    Reset();
    const QByteArray encoded = QFile::encodeName(path);
    sockaddr_un addr{};
    if (static_cast<size_t>(encoded.size()) >= sizeof(addr.sun_path)) {
      return false;
    }
    fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0) return false;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, encoded.constData(),
                static_cast<size_t>(encoded.size()) + 1);
    if (::connect(fd_, reinterpret_cast<const sockaddr*>(&addr),
                  sizeof(addr)) != 0) {
      Reset();
      return false;
    }
    return true;
  }

  bool Write(const char* data, size_t len) const {
    return fd_ >= 0 && ::send(fd_, data, len, MSG_NOSIGNAL) ==
                           static_cast<ssize_t>(len);
  }

  bool IsPeerClosed() const {
    if (fd_ < 0) return true;
    pollfd pfd{fd_, POLLIN, 0};
    const int pr = ::poll(&pfd, 1, 0);
    if (pr <= 0) return false;
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return true;
    if (pfd.revents & POLLIN) {
      char c = 0;
      const ssize_t n = ::recv(fd_, &c, 1, MSG_PEEK | MSG_DONTWAIT);
      return n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK);
    }
    return false;
  }

  int fd() const { return fd_; }

  void Reset() {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }

 private:
  int fd_ = -1;
};

bool RunClientAndPumpEvents(const std::string& cmd, bool* ok_out,
                            QString* err_out) {
  std::atomic<bool> done = false;
  bool ok = false;
  QString err;
  std::thread t([&]() {
    ok = SendIpcCommand(cmd, &err);
    done.store(true);
  });

  QElapsedTimer timer;
  timer.start();
  while (!done.load() && timer.elapsed() < 3000) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
  if (t.joinable()) t.join();
  if (ok_out) *ok_out = ok;
  if (err_out) *err_out = err;
  return done.load();
}

TEST(IpcServerTest, HandlesToggleQuitNoopAndUnknownCommands) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  QFile::setPermissions(tmp.path(), QFileDevice::ReadOwner |
                                        QFileDevice::WriteOwner |
                                        QFileDevice::ExeOwner);
  ScopedEnvVar env("XDG_RUNTIME_DIR", tmp.path());

  IpcServer server;
  QString start_err;
  ASSERT_TRUE(server.Start(&start_err)) << start_err.toStdString();

  int toggles = 0;
  int quits = 0;
  QObject::connect(&server, &IpcServer::ToggleRequested, [&]() { ++toggles; });
  QObject::connect(&server, &IpcServer::QuitRequested, [&]() { ++quits; });

  bool ok = false;
  QString err;
  ASSERT_TRUE(RunClientAndPumpEvents("toggle", &ok, &err));
  EXPECT_TRUE(ok) << err.toStdString();
  QCoreApplication::processEvents();
  EXPECT_EQ(toggles, 1);
  EXPECT_EQ(quits, 0);

  ASSERT_TRUE(RunClientAndPumpEvents("noop", &ok, &err));
  EXPECT_TRUE(ok) << err.toStdString();
  QCoreApplication::processEvents();
  EXPECT_EQ(toggles, 1);
  EXPECT_EQ(quits, 0);

  ASSERT_TRUE(RunClientAndPumpEvents("quit", &ok, &err));
  EXPECT_TRUE(ok) << err.toStdString();
  QCoreApplication::processEvents();
  EXPECT_EQ(quits, 1);

  ASSERT_TRUE(RunClientAndPumpEvents("bogus", &ok, &err));
  EXPECT_FALSE(ok);
  EXPECT_TRUE(err.contains("unknown command")) << err.toStdString();
}

TEST(IpcServerTest, EnforcesConcurrentClientCapAndIdleTimeout) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  QFile::setPermissions(tmp.path(), QFileDevice::ReadOwner |
                                        QFileDevice::WriteOwner |
                                        QFileDevice::ExeOwner);
  ScopedEnvVar env("XDG_RUNTIME_DIR", tmp.path());

  IpcServer server;
  QString start_err;
  ASSERT_TRUE(server.Start(&start_err)) << start_err.toStdString();

  int toggles = 0;
  QObject::connect(&server, &IpcServer::ToggleRequested, [&]() { ++toggles; });

  const QString sock_path = IpcSocketName();

  // Fill all 16 concurrent client slots with silent/partial connections.
  std::vector<std::unique_ptr<ScopedUnixSocket>> held;
  for (int i = 0; i < 16; ++i) {
    auto s = std::make_unique<ScopedUnixSocket>();
    ASSERT_TRUE(s->Connect(sock_path));
    if (i == 0) {
      // Partial command without newline (slowloris) should be dropped cleanly.
      ASSERT_TRUE(s->Write("tog", 3));
    }
    held.push_back(std::move(s));
  }
  QCoreApplication::processEvents();

  // The 17th concurrent client must be rejected immediately.
  ScopedUnixSocket extra;
  if (extra.Connect(sock_path)) {
    extra.Write("toggle\n", 7);
    QElapsedTimer t;
    t.start();
    while (!extra.IsPeerClosed() && t.elapsed() < 500) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    EXPECT_TRUE(extra.IsPeerClosed());
  }
  EXPECT_EQ(toggles, 0);

  // Wait past the 2s idle timeout so stalled clients are closed and cleaned up.
  QElapsedTimer idle_wait;
  idle_wait.start();
  while (idle_wait.elapsed() < 2600) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    bool all_closed = true;
    for (const auto& s : held) {
      if (!s->IsPeerClosed()) {
        all_closed = false;
        break;
      }
    }
    if (all_closed) break;
  }
  for (const auto& s : held) {
    EXPECT_TRUE(s->IsPeerClosed());
  }
  EXPECT_EQ(toggles, 0);

  // Once stalled slots clear, normal commands succeed again.
  bool ok = false;
  QString err;
  ASSERT_TRUE(RunClientAndPumpEvents("toggle", &ok, &err));
  EXPECT_TRUE(ok) << err.toStdString();
  QCoreApplication::processEvents();
  EXPECT_EQ(toggles, 1);
}

}  // namespace
}  // namespace launchy
