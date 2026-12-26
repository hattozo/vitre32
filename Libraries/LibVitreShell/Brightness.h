// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

#include <functional>

namespace Vitre {

// How bright the screens are: the one of a laptop through the kernel, and monitors
// through DDC/CI, for which the program ddcutil is needed. Monitors answer slowly, so
// all of that happens in the background.
class Brightness final : public QObject {
    Q_OBJECT
public:
    explicit Brightness(QObject* parent = nullptr);
    ~Brightness() override;

    bool IsAvailable() const { return !m_screens.isEmpty(); }
    bool IsKnown() const { return m_isKnown; } // whether all screens were asked
    int Percent() const;                       // of the first one
    void Set(int percent);                     // of all
    void Step(int percent);                    // so much more or less

    // For the tests: what ddcutil says
    static QList<int> ParseMonitors(QByteArray const& answer);                        // the numbers of their buses
    static bool ParseValue(QByteArray const& answer, int& value, int& most); // false if there is none

Q_SIGNALS:
    void Changed();

private:
    struct Screen {
        QString light; // in the kernel, or empty
        int bus { -1 };
        int value { 0 };
        int most { 0 };
        int wanted { -1 }; // percent, until it is told
    };
    void FindLight();
    void Ask(QStringList const& arguments, std::function<void(QByteArray const&)> then);
    void AskNext();
    void TellNext();

    QList<Screen> m_screens;
    QList<int> m_unknown; // buses
    QProcess m_program;
    QTimer m_patience;
    std::function<void(QByteArray const&)> m_then;
    bool m_isKnown { false };
    int m_step { 0 }; // that came before anything was known
    int m_first { -1 }; // the same for a value
};

}
