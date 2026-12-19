#ifndef LAUNCHY_CORE_RUNNER_COMMANDS_H_
#define LAUNCHY_CORE_RUNNER_COMMANDS_H_

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

namespace launchy {

struct RunnerCommand {
  QString id;
  QString name;
  QString keyword;
  QString program;
  QString arguments;
};

bool IsValidRunnerCommand(const RunnerCommand& cmd);
bool HasRunnerPlaceholder(const RunnerCommand& cmd);
QList<RunnerCommand> DefaultRunnerCommands();
QStringList SplitCommandArgs(QStringView raw);
QStringList BuildRunnerArgv(const RunnerCommand& cmd, QStringView query);

}  // namespace launchy

#endif  // LAUNCHY_CORE_RUNNER_COMMANDS_H_
