#pragma once

#include <QString>
#include <QStringList>
#include <QTextStream>

namespace karura2 {

QString usage();
QString udevRule();

// Runs one command without a display; 0 on success, 1 on failure with the
// reason on err. configFile is for the tests.
int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err, const QString &configFile);

} // namespace karura2
