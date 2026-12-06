#include "app/history_db.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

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

TEST(HistoryDbTest, PersistsLaunchesQueryChoicesRecentOrderAndDemotions) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  ScopedEnvVar env("XDG_DATA_HOME", tmp.path());

  {
    HistoryDb db;
    ASSERT_TRUE(db.Open());
    db.RecordLaunch(u"FI ", QStringLiteral("app:files"), 1000);
    db.RecordLaunch(u"fire", QStringLiteral("app:firefox"), 1010);
    db.RecordLaunch(u"fire", QStringLiteral("app:firefox"), 1020);
    db.RecordDemotion(QStringLiteral("app:noise"));
  }

  HistoryDb reopened;
  ASSERT_TRUE(reopened.Open());
  const QHash<QString, UsageStats> stats = reopened.LoadUsageStats();
  EXPECT_EQ(stats.value("app:files").launch_count, 1);
  EXPECT_EQ(stats.value("app:firefox").launch_count, 2);
  EXPECT_EQ(stats.value("app:firefox").last_used_epoch, 1020);
  EXPECT_EQ(stats.value("app:noise").demotions, 1);

  const QHash<QString, QString> choices = reopened.LoadQueryChoices();
  EXPECT_EQ(choices.value("fi"), "app:files");
  EXPECT_EQ(choices.value("fire"), "app:firefox");

  // Demoted-only items with 0 launches must not appear in recent IDs;
  // launched items are ordered newest-first.
  const QStringList recent = reopened.LoadRecentItemIds(10);
  EXPECT_EQ(recent, (QStringList{"app:firefox", "app:files"}));

  EXPECT_TRUE(reopened.LoadRecentItemIds(0).isEmpty());
  EXPECT_TRUE(reopened.LoadRecentItemIds(-5).isEmpty());
}

TEST(HistoryDbTest, PrunesCommandHistoryTo500Rows) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  ScopedEnvVar env("XDG_DATA_HOME", tmp.path());

  {
    HistoryDb db;
    ASSERT_TRUE(db.Open());
    for (int i = 0; i < 520; ++i) {
      db.RecordLaunch(QString("q%1").arg(i), QStringLiteral("app:test"),
                      1000 + i);
    }
  }

  const QString conn = QStringLiteral("verify_prune_conn");
  const QString db_path = tmp.path() + QStringLiteral("/") +
                          QCoreApplication::applicationName() +
                          QStringLiteral("/history.db");
  // Check whichever path HistoryDb opened under XDG_DATA_HOME.
  QString actual_path = db_path;
  if (!QFileInfo::exists(actual_path)) {
    QDir d(tmp.path());
    for (const QString& sub : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      const QString cand = tmp.path() + "/" + sub + "/history.db";
      if (QFileInfo::exists(cand)) {
        actual_path = cand;
        break;
      }
    }
  }
  ASSERT_TRUE(QFileInfo::exists(actual_path));

  int row_count = -1;
  {
    QSqlDatabase verify_db = QSqlDatabase::addDatabase("QSQLITE", conn);
    verify_db.setDatabaseName(actual_path);
    ASSERT_TRUE(verify_db.open());
    QSqlQuery q(verify_db);
    ASSERT_TRUE(q.exec("SELECT COUNT(*) FROM command_history"));
    ASSERT_TRUE(q.next());
    row_count = q.value(0).toInt();
    verify_db.close();
  }
  QSqlDatabase::removeDatabase(conn);
  EXPECT_LE(row_count, 500);
  EXPECT_EQ(row_count, 500);
}

}  // namespace
}  // namespace launchy
