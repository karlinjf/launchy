#include "app/history_db.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <cstdio>

#include "app/config_store.h"

namespace launchy {

HistoryDb::HistoryDb()
    : connection_name_("launchy_" +
                       QUuid::createUuid().toString(QUuid::Id128).left(8)) {}

HistoryDb::~HistoryDb() { Close(); }

void HistoryDb::TrimMemory() {
  if (!is_open_) {
    return;
  }
  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  if (db.isOpen()) {
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA shrink_memory;"));
  }
}

void HistoryDb::Close() {
  if (!is_open_) {
    return;
  }
  {
    QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
    if (db.isOpen()) {
      QSqlQuery q(db);
      q.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE);"));
      db.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name_);
  is_open_ = false;
}

bool HistoryDb::Open() {
  if (is_open_) {
    return true;
  }
  const QString db_path = ConfigStore::HistoryDbPath();
  const QString parent_dir = QFileInfo(db_path).absolutePath();
  QDir().mkpath(parent_dir);
#ifndef Q_OS_WIN
  const QString pdir = ConfigStore::PortableDataDir();
  if (pdir.isEmpty() || QDir::cleanPath(parent_dir) != QDir::cleanPath(pdir)) {
    QFile::setPermissions(parent_dir, QFileDevice::ReadOwner |
                                          QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner);
  }
#endif

  bool ok = true;
  {
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection_name_);
    db.setDatabaseName(db_path);
    if (!db.open()) {
      std::fprintf(stderr, "[db] failed to open %s: %s\n", qPrintable(db_path),
                   qPrintable(db.lastError().text()));
      ok = false;
    } else {
      QSqlQuery q(db);
      if (!q.exec("PRAGMA busy_timeout=3000;")) {
        std::fprintf(stderr, "[db] failed to set busy_timeout: %s\n",
                     qPrintable(q.lastError().text()));
      }
      if (!q.exec("PRAGMA journal_mode=WAL;")) {
        std::fprintf(stderr, "[db] failed to set WAL mode: %s\n",
                     qPrintable(q.lastError().text()));
      }
      q.exec(QStringLiteral("PRAGMA cache_size=-512;"));
      if (!q.exec("CREATE TABLE IF NOT EXISTS item_usage ("
                  "  item_id TEXT PRIMARY KEY,"
                  "  launch_count INTEGER NOT NULL DEFAULT 0,"
                  "  last_used_epoch INTEGER NOT NULL DEFAULT 0,"
                  "  demotions INTEGER NOT NULL DEFAULT 0"
                  ")") ||
          !q.exec("CREATE TABLE IF NOT EXISTS query_choices ("
                  "  query TEXT PRIMARY KEY,"
                  "  item_id TEXT NOT NULL,"
                  "  updated_epoch INTEGER NOT NULL DEFAULT 0"
                  ")") ||
          !q.exec("CREATE TABLE IF NOT EXISTS command_history ("
                  "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                  "  query TEXT NOT NULL,"
                  "  item_id TEXT NOT NULL,"
                  "  used_epoch INTEGER NOT NULL"
                  ")")) {
        std::fprintf(stderr, "[db] failed to initialize schema: %s\n",
                     qPrintable(q.lastError().text()));
        db.close();
        ok = false;
      } else {
#ifndef Q_OS_WIN
        QFile::setPermissions(
            db_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
      }
    }
  }
  if (!ok) {
    QSqlDatabase::removeDatabase(connection_name_);
    return false;
  }

  is_open_ = true;
  return true;
}

QHash<QString, UsageStats> HistoryDb::LoadUsageStats() const {
  QHash<QString, UsageStats> out;
  if (!is_open_) return out;

  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  QSqlQuery q(db);
  if (q.exec("SELECT item_id, launch_count, last_used_epoch, demotions FROM "
             "item_usage")) {
    while (q.next()) {
      UsageStats st;
      st.launch_count = q.value(1).toInt();
      st.last_used_epoch = q.value(2).toLongLong();
      st.demotions = q.value(3).toInt();
      out.insert(q.value(0).toString(), st);
    }
  }
  return out;
}

QHash<QString, QString> HistoryDb::LoadQueryChoices() const {
  QHash<QString, QString> out;
  if (!is_open_) return out;

  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  QSqlQuery q(db);
  if (q.exec("SELECT query, item_id FROM query_choices")) {
    while (q.next()) {
      out.insert(q.value(0).toString(), q.value(1).toString());
    }
  }
  return out;
}

QStringList HistoryDb::LoadRecentItemIds(int limit) const {
  QStringList out;
  if (!is_open_ || limit <= 0) return out;

  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  QSqlQuery q(db);
  q.prepare(
      "SELECT item_id FROM item_usage WHERE launch_count > 0 "
      "ORDER BY last_used_epoch DESC LIMIT :lim");
  q.bindValue(":lim", limit);
  if (q.exec()) {
    while (q.next()) {
      out.append(q.value(0).toString());
    }
  }
  return out;
}

void HistoryDb::RecordLaunch(QStringView query, const QString& item_id,
                             int64_t now_epoch) {
  if (!is_open_ || item_id.isEmpty()) return;

  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  const bool in_tx = db.transaction();

  auto fail_tx = [&](const char* step, const QSqlError& err) {
    std::fprintf(stderr, "[db] RecordLaunch %s failed: %s\n", step,
                 qPrintable(err.text()));
    if (in_tx) {
      db.rollback();
    }
  };

  QSqlQuery q(db);
  q.prepare(
      "INSERT INTO item_usage (item_id, launch_count, last_used_epoch, "
      "demotions) "
      "VALUES (:id, 1, :ts, 0) "
      "ON CONFLICT(item_id) DO UPDATE SET "
      "  launch_count = launch_count + 1,"
      "  last_used_epoch = :ts2");
  q.bindValue(":id", item_id);
  q.bindValue(":ts", static_cast<qlonglong>(now_epoch));
  q.bindValue(":ts2", static_cast<qlonglong>(now_epoch));
  if (!q.exec()) {
    fail_tx("item_usage", q.lastError());
    return;
  }

  QString trimmed = query.trimmed().toString().toLower();
  if (!trimmed.isEmpty()) {
    QSqlQuery qq(db);
    qq.prepare(
        "INSERT INTO query_choices (query, item_id, updated_epoch) "
        "VALUES (:q, :id, :ts) "
        "ON CONFLICT(query) DO UPDATE SET item_id = :id2, updated_epoch = "
        ":ts2");
    qq.bindValue(":q", trimmed);
    qq.bindValue(":id", item_id);
    qq.bindValue(":ts", static_cast<qlonglong>(now_epoch));
    qq.bindValue(":id2", item_id);
    qq.bindValue(":ts2", static_cast<qlonglong>(now_epoch));
    if (!qq.exec()) {
      fail_tx("query_choices", qq.lastError());
      return;
    }
  }

  QSqlQuery hq(db);
  hq.prepare(
      "INSERT INTO command_history (query, item_id, used_epoch) "
      "VALUES (:q, :id, :ts)");
  hq.bindValue(":q", trimmed);
  hq.bindValue(":id", item_id);
  hq.bindValue(":ts", static_cast<qlonglong>(now_epoch));
  if (!hq.exec()) {
    fail_tx("command_history", hq.lastError());
    return;
  }

  QSqlQuery prune(db);
  if (!prune.exec(
          "DELETE FROM command_history WHERE id NOT IN ("
          "  SELECT id FROM command_history ORDER BY id DESC LIMIT 500"
          ")")) {
    fail_tx("prune", prune.lastError());
    return;
  }

  if (in_tx && !db.commit()) {
    fail_tx("commit", db.lastError());
  }
}

void HistoryDb::RecordDemotion(const QString& item_id) {
  if (!is_open_ || item_id.isEmpty()) return;

  QSqlDatabase db = QSqlDatabase::database(connection_name_, false);
  const bool in_tx = db.transaction();

  QSqlQuery q(db);
  q.prepare(
      "INSERT INTO item_usage (item_id, launch_count, last_used_epoch, "
      "demotions) "
      "VALUES (:id, 0, 0, 1) "
      "ON CONFLICT(item_id) DO UPDATE SET demotions = demotions + 1");
  q.bindValue(":id", item_id);
  if (!q.exec()) {
    std::fprintf(stderr, "[db] RecordDemotion failed: %s\n",
                 qPrintable(q.lastError().text()));
    if (in_tx) {
      db.rollback();
    }
    return;
  }
  if (in_tx && !db.commit()) {
    std::fprintf(stderr, "[db] RecordDemotion commit failed: %s\n",
                 qPrintable(db.lastError().text()));
    db.rollback();
  }
}

}  // namespace launchy
