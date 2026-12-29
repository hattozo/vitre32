// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"
#include "Runner.h"
#include "Windows.h"
#include "WizardFrame.h"

#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>

namespace Vitre {

static auto const Tr = BackupText;

namespace {

// Of recdisc.exe, for USB drives instead of discs
class DiscWindow final : public QDialog {
public:
    DiscWindow()
    {
        setWindowTitle(Tr("Create a system repair disc"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("vitre32-repair-disc")));
        setFixedSize(470, 250);
        auto* headline = WizardFrame::Text(this, Tr("Select a USB drive to become the repair disc"), 20, 16, 430);
        auto large = headline->font();
        large.setPixelSize(16);
        headline->setFont(large);
        headline->setFixedHeight(24);
        WizardFrame::Text(this, Tr("A system repair disc can be used to boot your computer. It also contains Windows system recovery tools that can help you recover Windows from a serious error or restore your computer from a system image."), 20, 50, 430);
        WizardFrame::Text(this, Tr("&Drive:").remove(QLatin1Char('&')), 20, 116, 60);
        m_drive = new QComboBox(this);
        m_drive->setGeometry(80, 112, 280, 23);
        m_drive->setAccessibleName(Tr("Drive:"));
        m_refresh = WizardFrame::Button(this, Tr("&Refresh"), 368, 112, 82);
        connect(m_refresh, &QPushButton::clicked, this, &DiscWindow::Refresh);
        m_what = WizardFrame::Text(this, {}, 20, 146, 430);
        m_what->setFixedHeight(34);
        m_bar = new QProgressBar(this);
        m_bar->setRange(0, 0);
        m_bar->setTextVisible(false);
        m_bar->setGeometry(20, 184, 430, 14);
        m_bar->hide();
        m_create = WizardFrame::Button(this, Tr("C&reate disc"), 264, 212, 96);
        m_close = WizardFrame::Button(this, Tr("Cancel"), 368, 212, 82);
        connect(m_create, &QPushButton::clicked, this, &DiscWindow::Create);
        connect(m_close, &QPushButton::clicked, this, &QDialog::reject);
        Refresh();
    }

private:
    void Refresh()
    {
        m_drive->clear();
        QProcess process;
        process.start(ImageTools(), { QStringLiteral("sticks") });
        process.waitForFinished(10000);
        for (auto const& line : process.readAllStandardOutput().split('\n')) {
            auto const parsed = ToolLine::Parse(line);
            if (parsed.kind == QLatin1String("stick") && parsed.words.size() >= 3)
                m_drive->addItem(QIcon::fromTheme(QStringLiteral("drive-removable-media")), QStringLiteral("%1 (%2, %3)").arg(parsed.words[2].trimmed().isEmpty() ? Tr("Removable Disk") : parsed.words[2].trimmed(), parsed.words[0], SizeText(parsed.words[1].toLongLong())), parsed.words[0]);
        }
        m_create->setEnabled(m_drive->count());
        m_what->setText(m_drive->count() ? QString() : Tr("Insert a USB drive with at least 500 MB, and then click Refresh."));
    }
    void Create()
    {
        auto const disk = m_drive->currentData().toString();
        if (QMessageBox::warning(this, windowTitle(), Tr("Everything on this drive will be erased:\n\n%1\n\nDo you want to continue?").arg(m_drive->currentText()), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        m_tool = RootTool::Start(this, windowTitle(), Tr("create a system repair disc"), { QStringLiteral("repair-disc"), disk });
        if (!m_tool)
            return;
        for (QWidget* widget : { static_cast<QWidget*>(m_drive), static_cast<QWidget*>(m_refresh), static_cast<QWidget*>(m_create), static_cast<QWidget*>(m_close) })
            widget->setEnabled(false);
        m_bar->show();
        connect(m_tool.get(), &RootTool::Said, this, [this](QString const& what) { m_what->setText(Said(what.toStdString())); });
        connect(m_tool.get(), &RootTool::Finished, this, [this](bool isGood) {
            m_bar->hide();
            m_close->setEnabled(true);
            m_close->setText(Tr("Close"));
            m_isBusy = false;
            m_what->setText(isGood ? Tr("System repair disc complete. Label it, and choose it in the boot menu of your computer to start System Recovery Options.") : Said(m_tool->Error().toStdString()));
        });
        m_isBusy = true;
    }
    void reject() override
    {
        if (!m_isBusy)
            QDialog::reject();
    }

    std::unique_ptr<RootTool> m_tool;
    bool m_isBusy { false };
    QComboBox* m_drive;
    QPushButton* m_refresh;
    QPushButton* m_create;
    QPushButton* m_close;
    QLabel* m_what;
    QProgressBar* m_bar;
};

}

void MakeRepairDisc()
{
    DiscWindow window;
    window.exec();
}

}
