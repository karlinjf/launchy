#include "platform/linux/ipc_server.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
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
  std::vector<std::unique_ptr<QLocalSocket>> held;
  for (int i = 0; i < 16; ++i) {
    auto s = std::make_unique<QLocalSocket>();
    s->connectToServer(sock_path);
    ASSERT_TRUE(s->waitForConnected(1000));
    if (i == 0) {
      // Partial command without newline (slowloris) should be dropped cleanly.
      s->write("tog");
      s->flush();
    }
    held.push_back(std::move(s));
  }
  QCoreApplication::processEvents();

  // The 17th concurrent client must be rejected immediately.
  QLocalSocket extra;
  extra.connectToServer(sock_path);
  if (extra.waitForConnected(500)) {
    extra.write("toggle\n");
    extra.flush();
    QElapsedTimer t;
    t.start();
    while (extra.state() == QLocalSocket::ConnectedState &&
           t.elapsed() < 500) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    EXPECT_EQ(extra.state(), QLocalSocket::UnconnectedState);
  }
  EXPECT_EQ(toggles, 0);

  // Wait past the 2s idle timeout so stalled clients are aborted and cleaned up.
  QElapsedTimer idle_wait;
  idle_wait.start();
  while (idle_wait.elapsed() < 2600) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    bool all_closed = true;
    for (const auto& s : held) {
      if (s->state() != QLocalSocket::UnconnectedState) {
        all_closed = false;
        break;
      }
    }
    if (all_closed) break;
  }
  for (const auto& s : held) {
    EXPECT_EQ(s->state(), QLocalSocket::UnconnectedState);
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
