// SPDX-License-Identifier: GPL-2.0-or-later
// Stands in for systemctl: a script in a folder of its own. No test may run the
// real one.
#pragma once

#include <QByteArrayList>
#include <QFile>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

namespace hdsp {

class FakeSystemctl {
public:
    // There is none until put is called.
    QString program() const { return dir_.filePath(QStringLiteral("systemctl")); }
    QString settingsFile() const { return dir_.filePath(QStringLiteral("window.ini")); }

    // A systemd that knows the unit, in this state as "is-enabled" names it. The
    // script goes first and may do something else; $2 is the command.
    void put(const QString &state, const QString &script = {})
    {
        setState(state);
        write(program(), QStringLiteral("#!/bin/sh\n"
                                        "cd '%1' || exit\n"
                                        "echo \"$*\" >> calls\n"
                                        "%2\n"
                                        "case \"$2\" in\n"
                                        "show) echo loaded ;;\n"
                                        "is-enabled) cat state; grep -q '^enabled' state ;;\n"
                                        "enable) echo enabled > state; echo 'Created symlink.' >&2 ;;\n"
                                        "disable) echo disabled > state ;;\n"
                                        "*) exit 1 ;;\n"
                                        "esac\n").arg(dir_.path(), script));
        QFile::setPermissions(program(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    void setState(const QString &state) { write(dir_.filePath(QStringLiteral("state")), state + u'\n'); }
    QString state() const { return read(QStringLiteral("state")).trimmed(); }

    QStringList calls() const { return read(QStringLiteral("calls")).split(u'\n', Qt::SkipEmptyParts); }
    // Those that are to change something.
    QStringList changes() const
    {
        QStringList changes;
        for (const QString &call : calls())
            if (!call.startsWith(QLatin1String("--user show ")) && !call.startsWith(QLatin1String("--user is-enabled ")))
                changes.append(call);
        return changes;
    }

    // No systemd, no calls and no answer.
    void clear()
    {
        for (const char *name : { "systemctl", "state", "calls" })
            QFile::remove(dir_.filePath(QLatin1String(name)));
        QSettings settings(settingsFile(), QSettings::IniFormat);
        settings.clear();
    }

private:
    QString read(const QString &name) const
    {
        QFile file(dir_.filePath(name));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }
    static void write(const QString &path, const QString &text)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            qFatal("%s", qPrintable(file.errorString()));
        file.write(text.toUtf8());
    }

    QTemporaryDir dir_;
};

} // namespace hdsp
