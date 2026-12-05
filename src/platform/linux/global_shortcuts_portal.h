#ifndef LAUNCHY_PLATFORM_LINUX_GLOBAL_SHORTCUTS_PORTAL_H_
#define LAUNCHY_PLATFORM_LINUX_GLOBAL_SHORTCUTS_PORTAL_H_

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace launchy {

struct DbusShortcut {
  QString id;
  QVariantMap properties;
};

QDBusArgument& operator<<(QDBusArgument& arg, const DbusShortcut& shortcut);
const QDBusArgument& operator>>(const QDBusArgument& arg,
                                DbusShortcut& shortcut);

class GlobalShortcutsPortal : public QObject {
  Q_OBJECT

 public:
  explicit GlobalShortcutsPortal(QObject* parent = nullptr);
  ~GlobalShortcutsPortal() override;

  void Initialize();

 public slots:
  void ConfigureShortcuts();

 signals:
  void Activated(const QString& shortcut_id, const QString& activation_token);
  void StatusChanged(const QString& status);
  void ConfigureNotice(const QString& message);

 private slots:
  void OnCreateSessionResponse(uint code, const QVariantMap& results);
  void OnListShortcutsResponse(uint code, const QVariantMap& results);
  void OnBindShortcutsResponse(uint code, const QVariantMap& results);
  void OnPortalActivated(const QDBusObjectPath& session_handle,
                         const QString& shortcut_id, qulonglong timestamp,
                         const QVariantMap& options);
  void OnPortalShortcutsChanged(const QDBusMessage& msg);

 private:
  QString NextHandleToken() const;
  QString RequestPathForToken(const QString& token) const;
  void DisconnectRequests(QStringList* paths, const char* slot);
  void ListShortcuts();
  void BindShortcuts();
  void OpenDesktopShortcutSettings();

  QDBusConnection bus_;
  QString session_handle_;
  QString current_desktop_;
  uint portal_version_ = 1;
  QStringList create_request_paths_;
  QStringList list_request_paths_;
  QStringList bind_request_paths_;
};

}  // namespace launchy

Q_DECLARE_METATYPE(launchy::DbusShortcut)
Q_DECLARE_METATYPE(QList<launchy::DbusShortcut>)

#endif  // LAUNCHY_PLATFORM_LINUX_GLOBAL_SHORTCUTS_PORTAL_H_
