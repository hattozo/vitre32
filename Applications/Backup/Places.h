// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreBackup/Plan.h>

#include <QIcon>
#include <QString>

#include <vector>

class QWidget;

namespace Vitre {

// A drive where a backup can go
struct Destination {
    QString name; // "Backup (/run/media/...)"
    QIcon icon;
    QString root; // the folder that the user can write to
    QString type; // of the file system
    qint64 free { 0 };
    qint64 all { 0 };
    bool isRemovable { false };

    Backup::Location Location() const;
};

// All but those that the system is on, the best one first
std::vector<Destination> Destinations();
QString SizeText(qint64 bytes); // "59.91 GB"
QString DateText(std::time_t);
// "Every Sunday at 7:00 PM"
QString ScheduleText(Backup::Schedule const&);
QString DayText(Backup::Schedule const&);
QString HourText(int hour);

// A drive of the system, for an image: what ImageTools says
struct SystemDrive {
    QString mount;
    QString device;
    QString type;
    qint64 used { 0 }; // MB
    bool isRequired { false };
    QString label;

    QString Name() const;
};
std::vector<SystemDrive> SystemDrives(QString* problem = nullptr);
QString ImageTools();
// How ImageTools finds the location again when nobody is there
QString ImageTarget(Backup::Location const&);

// What ImageTools tells while it works. Returns false for other lines.
struct ToolLine {
    QString kind;
    QStringList words;
    static ToolLine Parse(QByteArray const&);
};

// Lets the backup run by the schedule. Returns why that did not work.
QString Schedule(Backup::Plan const&);
// The same for system images, which root makes; asks for the password if something changes.
bool ScheduleImage(QWidget*, Backup::Plan const&, Backup::Plan const& before);

// Programs of ours translate what the library says.
QString Said(std::string const&);

}
