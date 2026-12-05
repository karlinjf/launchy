#include "platform/linux/ipc_server.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <thread>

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

}  // namespace
}  // namespace launchy
