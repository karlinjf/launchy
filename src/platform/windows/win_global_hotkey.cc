#include "platform/windows/win_global_hotkey.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cstdio>

namespace launchy {
namespace {

constexpr int kHotkeyId = 1;

bool ParseHotkeySpec(const QString& spec, UINT* mods_out, UINT* vk_out,
                     QString* normalized_out) {
  const QString trimmed = spec.trimmed();
  if (trimmed.isEmpty()) return false;

  const QStringList parts = trimmed.split(u'+', Qt::SkipEmptyParts);
  if (parts.isEmpty()) return false;

  UINT mods = 0;
  QString key_token;
  for (int i = 0; i < parts.size(); ++i) {
    const QString tok = parts[i].trimmed();
    const QString lower = tok.toLower();
    if (i < parts.size() - 1) {
      if (lower == "alt") {
        mods |= MOD_ALT;
      } else if (lower == "ctrl" || lower == "control") {
        mods |= MOD_CONTROL;
      } else if (lower == "shift") {
        mods |= MOD_SHIFT;
      } else if (lower == "meta" || lower == "win" || lower == "super") {
        mods |= MOD_WIN;
      } else {
        return false;
      }
    } else {
      key_token = tok;
    }
  }

  if (mods == 0 || key_token.isEmpty()) {
    return false;
  }

  UINT vk = 0;
  const QString kl = key_token.toLower();
  if (kl == "space") {
    vk = VK_SPACE;
  } else if (kl == "tab") {
    vk = VK_TAB;
  } else if (kl == "return" || kl == "enter") {
    vk = VK_RETURN;
  } else if (kl == "esc" || kl == "escape") {
    vk = VK_ESCAPE;
  } else if (kl == "backspace") {
    vk = VK_BACK;
  } else if (kl == "insert" || kl == "ins") {
    vk = VK_INSERT;
  } else if (kl == "delete" || kl == "del") {
    vk = VK_DELETE;
  } else if (kl == "home") {
    vk = VK_HOME;
  } else if (kl == "end") {
    vk = VK_END;
  } else if (kl.startsWith(u'f') && kl.size() >= 2 && kl.size() <= 3) {
    bool ok = false;
    const int fnum = kl.mid(1).toInt(&ok);
    if (ok && fnum >= 1 && fnum <= 24) {
      vk = static_cast<UINT>(VK_F1 + fnum - 1);
    }
  } else if (key_token.size() == 1) {
    const QChar ch = key_token[0].toUpper();
    if (ch >= u'A' && ch <= u'Z') {
      vk = static_cast<UINT>(ch.unicode());
    } else if (ch >= u'0' && ch <= u'9') {
      vk = static_cast<UINT>(ch.unicode());
    }
  }

  if (vk == 0) {
    return false;
  }

  *mods_out = mods;
  *vk_out = vk;
  if (normalized_out) {
    *normalized_out = trimmed;
  }
  return true;
}

}  // namespace

WinGlobalHotkey::WinGlobalHotkey(QString initial_hotkey, QObject* parent)
    : QObject(parent),
      hotkey_(initial_hotkey.trimmed().isEmpty() ? QStringLiteral("Alt+Space")
                                                 : initial_hotkey.trimmed()) {}

WinGlobalHotkey::~WinGlobalHotkey() {
  UnregisterCurrentHotkey();
  if (filter_installed_ && QCoreApplication::instance()) {
    QCoreApplication::instance()->removeNativeEventFilter(this);
    filter_installed_ = false;
  }
}

void WinGlobalHotkey::Initialize() {
  if (!filter_installed_ && QCoreApplication::instance()) {
    QCoreApplication::instance()->installNativeEventFilter(this);
    filter_installed_ = true;
  }
  if (!RegisterCurrentHotkey()) {
    emit StatusChanged(QString("Unavailable (%1)").arg(hotkey_));
  }
}

bool WinGlobalHotkey::RegisterCurrentHotkey() {
  UnregisterCurrentHotkey();
  UINT mods = 0;
  UINT vk = 0;
  QString norm;
  if (!ParseHotkeySpec(hotkey_, &mods, &vk, &norm)) {
    return false;
  }
  if (::RegisterHotKey(nullptr, kHotkeyId, mods | MOD_NOREPEAT, vk) == FALSE) {
    std::fprintf(stderr, "[hotkey] RegisterHotKey(%s) failed: %lu\n",
                 qPrintable(hotkey_), ::GetLastError());
    return false;
  }
  hotkey_ = norm;
  registered_ = true;
  emit StatusChanged(hotkey_);
  return true;
}

void WinGlobalHotkey::UnregisterCurrentHotkey() {
  if (registered_) {
    ::UnregisterHotKey(nullptr, kHotkeyId);
    registered_ = false;
  }
}

void WinGlobalHotkey::ConfigureShortcuts() {
  const bool was_registered = registered_;
  UnregisterCurrentHotkey();

  QWidget* parent = QApplication::activeModalWidget();
  if (!parent) {
    parent = QApplication::activeWindow();
  }
  QDialog dlg(parent);
  dlg.setWindowFlag(Qt::WindowStaysOnTopHint, true);
  dlg.setWindowTitle(QStringLiteral("Configure Global Hotkey"));
  dlg.setMinimumWidth(340);

  auto* layout = new QVBoxLayout(&dlg);
  layout->setContentsMargins(18, 18, 18, 16);
  layout->setSpacing(12);

  auto* label = new QLabel(
      QStringLiteral("Press your desired shortcut (e.g. Alt+Space or "
                     "Ctrl+Space):"),
      &dlg);
  label->setWordWrap(true);
  layout->addWidget(label);

  auto* seq_edit = new QKeySequenceEdit(QKeySequence(hotkey_), &dlg);
  seq_edit->setMaximumSequenceLength(1);
  layout->addWidget(seq_edit);
  seq_edit->setFocus();

  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg,
                   &QDialog::reject);
  layout->addWidget(buttons);

  auto restore_previous = [this, was_registered]() {
    if (was_registered) {
      if (!RegisterCurrentHotkey()) {
        emit StatusChanged(QString("Unavailable (%1)").arg(hotkey_));
      }
    }
  };

  dlg.raise();
  dlg.activateWindow();
  if (dlg.exec() != QDialog::Accepted) {
    restore_previous();
    return;
  }

  const QString next =
      seq_edit->keySequence().toString(QKeySequence::PortableText);
  if (next.isEmpty()) {
    restore_previous();
    return;
  }

  const QString prev = hotkey_;
  hotkey_ = next;
  if (!RegisterCurrentHotkey()) {
    hotkey_ = prev;
    if (!RegisterCurrentHotkey()) {
      emit StatusChanged(QString("Unavailable (%1)").arg(hotkey_));
    }
    emit ConfigureNotice(
        QString("Could not bind \"%1\" (already in use or invalid)").arg(next));
    return;
  }

  emit HotkeyPersisted(hotkey_);
  emit ConfigureNotice(QString("Global hotkey updated to %1").arg(hotkey_));
}

bool WinGlobalHotkey::nativeEventFilter(const QByteArray& event_type,
                                        void* message, qintptr* /*result*/) {
  if (event_type == "windows_generic_MSG" ||
      event_type == "windows_dispatcher_MSG") {
    const MSG* msg = static_cast<const MSG*>(message);
    if (msg && msg->message == WM_HOTKEY &&
        static_cast<int>(msg->wParam) == kHotkeyId) {
      emit Activated(QStringLiteral("toggle"), QString());
      return true;
    }
  }
  return false;
}

}  // namespace launchy
