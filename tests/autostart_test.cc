#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

#include "platform/linux/linux_platform.h"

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

TEST(AutostartTest, ManagesUserDesktopFileAndRespectsSystemXdgAutostart) {
  QTemporaryDir cfg_home;
  QTemporaryDir sys_cfg_dir;
  ASSERT_TRUE(cfg_home.isValid());
  ASSERT_TRUE(sys_cfg_dir.isValid());

  ScopedEnvVar env_home("XDG_CONFIG_HOME", cfg_home.path());
  ScopedEnvVar env_dirs("XDG_CONFIG_DIRS", sys_cfg_dir.path());

  LinuxPlatform platform;
  const QString user_desktop =
      cfg_home.path() +
      QStringLiteral("/autostart/net.launchy.Launchy.desktop");

  // Initially neither user nor system autostart file exists.
  EXPECT_FALSE(platform.IsAutostartEnabled());

  // Enabling writes user desktop file with --hidden; disabling removes it.
  EXPECT_TRUE(platform.SetAutostartEnabled(true));
  EXPECT_TRUE(QFileInfo::exists(user_desktop));
  EXPECT_TRUE(platform.IsAutostartEnabled());
  {
    QFile f(user_desktop);
    ASSERT_TRUE(f.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(f.readAll());
    EXPECT_TRUE(text.contains("--hidden"));
    EXPECT_TRUE(text.contains("X-GNOME-Autostart-enabled=true"));
  }

  EXPECT_TRUE(platform.SetAutostartEnabled(false));
  EXPECT_FALSE(QFileInfo::exists(user_desktop));
  EXPECT_FALSE(platform.IsAutostartEnabled());

  // When system-wide /etc/xdg/autostart file exists, default is enabled.
  const QString sys_autostart_dir = sys_cfg_dir.path() + "/autostart";
  ASSERT_TRUE(QDir().mkpath(sys_autostart_dir));
  {
    QFile f(sys_autostart_dir + "/net.launchy.Launchy.desktop");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Text));
    f.write("[Desktop Entry]\nType=Application\nExec=launchy --hidden\n");
  }
  EXPECT_TRUE(platform.IsAutostartEnabled());

  // Opting out creates a Hidden=true user override instead of deleting nothing.
  EXPECT_TRUE(platform.SetAutostartEnabled(false));
  EXPECT_TRUE(QFileInfo::exists(user_desktop));
  EXPECT_FALSE(platform.IsAutostartEnabled());

  // Re-enabling writes an active override with Hidden=false.
  EXPECT_TRUE(platform.SetAutostartEnabled(true));
  EXPECT_TRUE(platform.IsAutostartEnabled());
}

}  // namespace
}  // namespace launchy
