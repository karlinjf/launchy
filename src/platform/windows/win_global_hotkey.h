#ifndef LAUNCHY_PLATFORM_WINDOWS_WIN_GLOBAL_HOTKEY_H_
#define LAUNCHY_PLATFORM_WINDOWS_WIN_GLOBAL_HOTKEY_H_

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QObject>
#include <QString>

namespace launchy {

class WinGlobalHotkey : public QObject, public QAbstractNativeEventFilter {
  Q_OBJECT

 public:
  explicit WinGlobalHotkey(QString initial_hotkey, QObject* parent = nullptr);
  ~WinGlobalHotkey() override;

  void Initialize();

 public slots:
  void ConfigureShortcuts();

 signals:
  void Activated(const QString& shortcut_id, const QString& activation_token);
  void StatusChanged(const QString& status);
  void ConfigureNotice(const QString& message);
  void HotkeyPersisted(const QString& hotkey);

 protected:
  bool nativeEventFilter(const QByteArray& event_type, void* message,
                         qintptr* result) override;

 private:
  bool RegisterCurrentHotkey();
  void UnregisterCurrentHotkey();

  QString hotkey_;
  bool registered_ = false;
  bool filter_installed_ = false;
};

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_WINDOWS_WIN_GLOBAL_HOTKEY_H_
