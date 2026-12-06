#include "platform/linux/global_shortcuts_portal.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <cstdio>

namespace launchy {
namespace {

constexpr char kPortalDest[] = "org.freedesktop.portal.Desktop";
constexpr char kPortalPath[] = "/org/freedesktop/portal/desktop";
constexpr char kShortcutsIface[] = "org.freedesktop.portal.GlobalShortcuts";
constexpr char kRequestIface[] = "org.freedesktop.portal.Request";
constexpr char kRegistryIface[] = "org.freedesktop.host.portal.Registry";
constexpr char kPropertiesIface[] = "org.freedesktop.DBus.Properties";
constexpr char kAppId[] = "net.launchy.Launchy";

QString FormatShortcutList(const QList<DbusShortcut>& shortcuts) {
  QStringList parts;
  for (const auto& s : shortcuts) {
    QString trig = s.properties.value("trigger_description").toString();
    parts << (s.id + " -> " + (trig.isEmpty() ? "?" : trig));
  }
  return parts.join(", ");
}

}  // namespace

QDBusArgument& operator<<(QDBusArgument& arg, const DbusShortcut& shortcut) {
  arg.beginStructure();
  arg << shortcut.id << shortcut.properties;
  arg.endStructure();
  return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg,
                                DbusShortcut& shortcut) {
  arg.beginStructure();
  arg >> shortcut.id >> shortcut.properties;
  arg.endStructure();
  return arg;
}

GlobalShortcutsPortal::GlobalShortcutsPortal(QObject* parent)
    : QObject(parent),
      bus_(QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                         "launchy_portal")),
      current_desktop_(qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower()) {
  qDBusRegisterMetaType<DbusShortcut>();
  qDBusRegisterMetaType<QList<DbusShortcut>>();
}

GlobalShortcutsPortal::~GlobalShortcutsPortal() {
  DisconnectRequests(&create_request_paths_,
                     SLOT(OnCreateSessionResponse(uint, QVariantMap)));
  DisconnectRequests(&list_request_paths_,
                     SLOT(OnListShortcutsResponse(uint, QVariantMap)));
  DisconnectRequests(&bind_request_paths_,
                     SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
  if (bus_.isConnected()) {
    bus_.disconnect(kPortalDest, kPortalPath, kShortcutsIface, "Activated",
                    this,
                    SLOT(OnPortalActivated(QDBusObjectPath, QString, qulonglong,
                                           QVariantMap)));
    bus_.disconnect(kPortalDest, kPortalPath, kShortcutsIface,
                    "ShortcutsChanged", this,
                    SLOT(OnPortalShortcutsChanged(QDBusMessage)));
    QDBusConnection::disconnectFromBus("launchy_portal");
  }
}

void GlobalShortcutsPortal::DisconnectRequests(QStringList* paths,
                                               const char* slot) {
  for (const QString& path : *paths) {
    bus_.disconnect(kPortalDest, path, kRequestIface, "Response", this, slot);
  }
  paths->clear();
}

QString GlobalShortcutsPortal::NextHandleToken() const {
  return "l2_" + QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QString GlobalShortcutsPortal::RequestPathForToken(const QString& token) const {
  QString sender = bus_.baseService();
  if (sender.startsWith(':')) {
    sender.remove(0, 1);
  }
  sender.replace('.', '_');
  return "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
}

void GlobalShortcutsPortal::Initialize() {
  if (!bus_.isConnected()) {
    emit StatusChanged("D-Bus session unavailable");
    return;
  }

  // Register host app ID on this dedicated connection before CreateSession.
  QDBusMessage reg = QDBusMessage::createMethodCall(kPortalDest, kPortalPath,
                                                    kRegistryIface, "Register");
  reg << QString(kAppId) << QVariantMap();
  QDBusMessage reg_reply = bus_.call(reg, QDBus::Block, 2000);
  if (reg_reply.type() == QDBusMessage::ErrorMessage) {
    std::fprintf(stderr, "[portal] Registry.Register warning: %s\n",
                 qPrintable(reg_reply.errorMessage()));
  } else {
    std::fprintf(stderr, "[portal] registered host app %s\n", kAppId);
  }

  bus_.connect(kPortalDest, kPortalPath, kShortcutsIface, "Activated", this,
               SLOT(OnPortalActivated(QDBusObjectPath, QString, qulonglong,
                                      QVariantMap)));
  bus_.connect(kPortalDest, kPortalPath, kShortcutsIface, "ShortcutsChanged",
               this, SLOT(OnPortalShortcutsChanged(QDBusMessage)));

  QDBusMessage ver_call = QDBusMessage::createMethodCall(
      kPortalDest, kPortalPath, kPropertiesIface, "Get");
  ver_call << QString::fromLatin1(kShortcutsIface) << QStringLiteral("version");
  QDBusReply<QDBusVariant> ver_reply = bus_.call(ver_call, QDBus::Block, 2000);
  if (ver_reply.isValid()) {
    bool ok = false;
    const uint v = ver_reply.value().variant().toUInt(&ok);
    if (ok && v > 0) {
      portal_version_ = v;
    }
  }
  std::fprintf(stderr, "[portal] GlobalShortcuts version=%u\n",
               portal_version_);

  const QString handle_token = NextHandleToken();
  const QString session_token = "sess_" + handle_token;
  const QString expected_path = RequestPathForToken(handle_token);

  DisconnectRequests(&create_request_paths_,
                     SLOT(OnCreateSessionResponse(uint, QVariantMap)));
  bus_.connect(kPortalDest, expected_path, kRequestIface, "Response", this,
               SLOT(OnCreateSessionResponse(uint, QVariantMap)));
  create_request_paths_.append(expected_path);

  QVariantMap options;
  options.insert("handle_token", handle_token);
  options.insert("session_handle_token", session_token);

  QDBusMessage call = QDBusMessage::createMethodCall(
      kPortalDest, kPortalPath, kShortcutsIface, "CreateSession");
  call << options;

  QDBusReply<QDBusObjectPath> reply = bus_.call(call, QDBus::Block, 5000);
  if (!reply.isValid()) {
    DisconnectRequests(&create_request_paths_,
                       SLOT(OnCreateSessionResponse(uint, QVariantMap)));
    std::fprintf(stderr, "[portal] CreateSession error: %s\n",
                 qPrintable(reply.error().message()));
    emit StatusChanged("Portal shortcut unavailable");
    return;
  }
  if (reply.value().path() != expected_path) {
    DisconnectRequests(&create_request_paths_,
                       SLOT(OnCreateSessionResponse(uint, QVariantMap)));
    bus_.connect(kPortalDest, reply.value().path(), kRequestIface, "Response",
                 this, SLOT(OnCreateSessionResponse(uint, QVariantMap)));
    create_request_paths_.append(reply.value().path());
  }
}

void GlobalShortcutsPortal::OnCreateSessionResponse(
    uint code, const QVariantMap& results) {
  DisconnectRequests(&create_request_paths_,
                     SLOT(OnCreateSessionResponse(uint, QVariantMap)));
  if (code != 0) {
    std::fprintf(stderr, "[portal] CreateSession failed (code=%u)\n", code);
    emit StatusChanged("Portal shortcut denied");
    return;
  }
  session_handle_ = results.value("session_handle").toString();
  if (session_handle_.isEmpty()) {
    session_handle_ =
        results.value("session_handle").value<QDBusObjectPath>().path();
  }
  std::fprintf(stderr, "[portal] session created: %s\n",
               qPrintable(session_handle_));
  ListShortcuts();
}

void GlobalShortcutsPortal::ListShortcuts() {
  if (session_handle_.isEmpty()) return;

  const QString handle_token = NextHandleToken();
  const QString expected_path = RequestPathForToken(handle_token);
  DisconnectRequests(&list_request_paths_,
                     SLOT(OnListShortcutsResponse(uint, QVariantMap)));
  bus_.connect(kPortalDest, expected_path, kRequestIface, "Response", this,
               SLOT(OnListShortcutsResponse(uint, QVariantMap)));
  list_request_paths_.append(expected_path);

  QVariantMap options;
  options.insert("handle_token", handle_token);

  QDBusMessage call = QDBusMessage::createMethodCall(
      kPortalDest, kPortalPath, kShortcutsIface, "ListShortcuts");
  call << QDBusObjectPath(session_handle_) << options;

  QDBusReply<QDBusObjectPath> reply = bus_.call(call, QDBus::Block, 5000);
  if (!reply.isValid()) {
    DisconnectRequests(&list_request_paths_,
                       SLOT(OnListShortcutsResponse(uint, QVariantMap)));
    std::fprintf(stderr, "[portal] ListShortcuts error: %s\n",
                 qPrintable(reply.error().message()));
    BindShortcuts();
    return;
  }
  if (reply.value().path() != expected_path) {
    DisconnectRequests(&list_request_paths_,
                       SLOT(OnListShortcutsResponse(uint, QVariantMap)));
    bus_.connect(kPortalDest, reply.value().path(), kRequestIface, "Response",
                 this, SLOT(OnListShortcutsResponse(uint, QVariantMap)));
    list_request_paths_.append(reply.value().path());
  }
}

void GlobalShortcutsPortal::OnListShortcutsResponse(
    uint code, const QVariantMap& results) {
  DisconnectRequests(&list_request_paths_,
                     SLOT(OnListShortcutsResponse(uint, QVariantMap)));
  if (code == 0 && results.contains("shortcuts")) {
    QList<DbusShortcut> existing =
        qdbus_cast<QList<DbusShortcut>>(results.value("shortcuts"));
    for (const auto& s : existing) {
      if (s.id == "toggle") {
        QString desc = FormatShortcutList(existing);
        std::fprintf(stderr, "[portal] existing shortcut active: %s\n",
                     qPrintable(desc));
        emit StatusChanged(desc);
        return;
      }
    }
  }
  BindShortcuts();
}

void GlobalShortcutsPortal::BindShortcuts() {
  if (session_handle_.isEmpty()) return;

  const QString handle_token = NextHandleToken();
  const QString expected_path = RequestPathForToken(handle_token);
  DisconnectRequests(&bind_request_paths_,
                     SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
  bus_.connect(kPortalDest, expected_path, kRequestIface, "Response", this,
               SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
  bind_request_paths_.append(expected_path);

  DbusShortcut toggle;
  toggle.id = "toggle";
  toggle.properties.insert("description", QString("Toggle Launchy"));
  toggle.properties.insert("preferred_trigger", QString("CTRL+space"));

  QList<DbusShortcut> list;
  list.append(toggle);

  QVariantMap options;
  options.insert("handle_token", handle_token);

  QDBusMessage call = QDBusMessage::createMethodCall(
      kPortalDest, kPortalPath, kShortcutsIface, "BindShortcuts");
  call << QDBusObjectPath(session_handle_) << QVariant::fromValue(list)
       << QString() << options;

  QDBusReply<QDBusObjectPath> reply = bus_.call(call, QDBus::Block, 5000);
  if (!reply.isValid()) {
    DisconnectRequests(&bind_request_paths_,
                       SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
    std::fprintf(stderr, "[portal] BindShortcuts error: %s\n",
                 qPrintable(reply.error().message()));
    emit StatusChanged("Bind failed — use `launchy toggle`");
    return;
  }
  if (reply.value().path() != expected_path) {
    DisconnectRequests(&bind_request_paths_,
                       SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
    bus_.connect(kPortalDest, reply.value().path(), kRequestIface, "Response",
                 this, SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
    bind_request_paths_.append(reply.value().path());
  }
}

void GlobalShortcutsPortal::OnBindShortcutsResponse(
    uint code, const QVariantMap& results) {
  DisconnectRequests(&bind_request_paths_,
                     SLOT(OnBindShortcutsResponse(uint, QVariantMap)));
  if (code != 0) {
    std::fprintf(stderr, "[portal] BindShortcuts rejected (code=%u)\n", code);
    emit StatusChanged("Shortcut skipped — use `launchy toggle`");
    return;
  }
  QList<DbusShortcut> bound =
      qdbus_cast<QList<DbusShortcut>>(results.value("shortcuts"));
  QString desc = FormatShortcutList(bound);
  std::fprintf(stderr, "[portal] bound shortcuts: %s\n", qPrintable(desc));
  emit StatusChanged(desc.isEmpty() ? "Shortcut bound" : desc);
}

void GlobalShortcutsPortal::ConfigureShortcuts() {
  if (!session_handle_.isEmpty() && portal_version_ >= 2) {
    QDBusMessage call = QDBusMessage::createMethodCall(
        kPortalDest, kPortalPath, kShortcutsIface, "ConfigureShortcuts");
    call << QDBusObjectPath(session_handle_) << QString() << QVariantMap();
    QDBusPendingCall pending = bus_.asyncCall(call);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher]() {
              watcher->deleteLater();
              QDBusPendingReply<> reply(*watcher);
              if (reply.isError()) {
                std::fprintf(stderr, "[portal] ConfigureShortcuts error: %s\n",
                             qPrintable(reply.error().message()));
                OpenDesktopShortcutSettings();
              }
            });
    return;
  }

  std::fprintf(
      stderr,
      "[portal] ConfigureShortcuts unavailable (version=%u, "
      "session=%s); opening desktop keyboard settings\n",
      portal_version_,
      session_handle_.isEmpty() ? "<none>" : qPrintable(session_handle_));
  OpenDesktopShortcutSettings();
}

void GlobalShortcutsPortal::OpenDesktopShortcutSettings() {
  auto try_launch = [this](const QString& program, const QStringList& args,
                           const QString& notice) -> bool {
    const QString exe = QStandardPaths::findExecutable(program);
    if (exe.isEmpty()) return false;
    if (!QProcess::startDetached(exe, args)) return false;
    std::fprintf(stderr, "[portal] launched desktop shortcut settings: %s %s\n",
                 qPrintable(exe), qPrintable(args.join(' ')));
    emit ConfigureNotice(notice);
    return true;
  };

  const QString gnome_notice = QStringLiteral(
      "Opened Launchy in GNOME Settings — click \"Global Shortcuts\" to "
      "change your hotkey");
  const QStringList gnome_args = {QStringLiteral("applications"),
                                  QString::fromLatin1(kAppId)};
  const QString kde_notice = QStringLiteral("Opened KDE Shortcuts Settings");
  const QString xfce_notice = QStringLiteral("Opened XFCE Keyboard Settings");
  const QString cinnamon_notice =
      QStringLiteral("Opened Cinnamon Keyboard Settings");
  const QString mate_notice = QStringLiteral("Opened MATE Keyboard Shortcuts");

  if (current_desktop_.contains("gnome") ||
      current_desktop_.contains("ubuntu") ||
      current_desktop_.contains("unity")) {
    if (try_launch("gnome-control-center", gnome_args, gnome_notice)) return;
  } else if (current_desktop_.contains("kde")) {
    if (try_launch("systemsettings", {"kcm_keys"}, kde_notice) ||
        try_launch("kcmshell6", {"kcm_keys"}, kde_notice) ||
        try_launch("kcmshell5", {"kcm_keys"}, kde_notice)) {
      return;
    }
  } else if (current_desktop_.contains("xfce")) {
    if (try_launch("xfce4-keyboard-settings", {}, xfce_notice)) return;
  } else if (current_desktop_.contains("cinnamon")) {
    if (try_launch("cinnamon-settings", {"keyboard"}, cinnamon_notice)) return;
  } else if (current_desktop_.contains("mate")) {
    if (try_launch("mate-keybinding-properties", {}, mate_notice)) return;
  }

  if (try_launch("gnome-control-center", gnome_args, gnome_notice) ||
      try_launch("systemsettings", {"kcm_keys"}, kde_notice) ||
      try_launch("kcmshell6", {"kcm_keys"}, kde_notice) ||
      try_launch("xfce4-keyboard-settings", {}, xfce_notice) ||
      try_launch("cinnamon-settings", {"keyboard"}, cinnamon_notice) ||
      try_launch("mate-keybinding-properties", {}, mate_notice)) {
    return;
  }

  std::fprintf(stderr,
               "[portal] warning: could not launch any desktop keyboard "
               "settings tool\n");
  emit ConfigureNotice(
      "Open your desktop Keyboard Settings or bind a shortcut to `launchy "
      "toggle`");
}

void GlobalShortcutsPortal::OnPortalShortcutsChanged(const QDBusMessage& msg) {
  if (msg.arguments().size() < 2) return;
  const QDBusObjectPath session_path =
      msg.arguments().at(0).value<QDBusObjectPath>();
  if (!session_handle_.isEmpty() && session_path.path() != session_handle_) {
    return;
  }
  const QList<DbusShortcut> updated =
      qdbus_cast<QList<DbusShortcut>>(msg.arguments().at(1));
  const QString desc = FormatShortcutList(updated);
  std::fprintf(stderr, "[portal] ShortcutsChanged: %s\n", qPrintable(desc));
  emit StatusChanged(desc.isEmpty() ? QStringLiteral("Shortcut unbound")
                                    : desc);
}

void GlobalShortcutsPortal::OnPortalActivated(
    const QDBusObjectPath& session_handle, const QString& shortcut_id,
    qulonglong /*timestamp*/, const QVariantMap& options) {
  if (session_handle_.isEmpty() || session_handle.path() != session_handle_) {
    return;
  }
  const QString token = options.value("activation_token").toString();
  std::fprintf(stderr, "[portal] Activated shortcut=%s token=%s\n",
               qPrintable(shortcut_id), qPrintable(token));
  if (shortcut_id == "toggle") {
    emit Activated(shortcut_id, token);
  }
}

}  // namespace launchy
