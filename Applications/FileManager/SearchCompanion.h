// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreExplorer/SearchResults.h>

#include <QScrollArea>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSpinBox;

namespace Vitre {

class Figure;

// The pane beside the files in which Windows XP searches: a balloon with questions, and
// below it a dog that listens. The words are those of the original.
class SearchCompanion final : public QWidget {
    Q_OBJECT
public:
    explicit SearchCompanion(QWidget* parent = nullptr);
    void Begin(QString const& directory); // where it looks at first
    void SetProgress(int found, bool isRunning);
    void SetLookingIn(QString const& directory);
    QSize sizeHint() const override { return { 204, 400 }; }

    enum class Page { Home, Media, Documents, Everything, Internet, Preferences, Running, Done, Rang, Characters };
    Page Now() const { return m_page; }
    void Show(Page);

Q_SIGNALS:
    void Wanted(SearchCriteria const&);
    void StopWanted();
    void Closed();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;

private:
    class Section;
    // What pages are made of. Each goes below the one before.
    QLabel* AddText(QString const&, bool isBold = false, int gap = 4);
    void AddLink(char const* icon, QString const&, std::function<void()>, char const* fallback = "");
    QLineEdit* AddField(QString const& label, QString const& text = {});
    QRadioButton* AddChoice(QString const&, QWidget* group);
    QCheckBox* AddCheck(QString const&, bool isOn);
    QComboBox* AddPlaces();
    void AddWhen(QWidget* group);
    void AddHowLarge(QWidget* group);
    void AddMore();
    void AddButtons(std::initializer_list<std::pair<QString, std::function<void()>>>);
    void Put(QWidget*, int height, int gap = 4, int indent = 0);

    void Build();
    void BuildRunning();
    void Arrange();
    void Search();
    void LoadFigure();
    int BubbleBottom() const;

    Page m_page { Page::Home };
    Page m_before { Page::Home }; // of the menu of the dog
    QString m_directory;
    Figure* m_figure;
    QScrollArea* m_area;
    QWidget* m_inside { nullptr };
    QWidget* m_foot { nullptr }; // its buttons, which don't scroll
    int m_y { 0 };
    int m_footHeight { 0 };
    QRect m_bubble;

    // What the user has chosen. It stays for "Back" and "refine this search".
    struct Form {
        QString name;
        QString text;
        QString place;
        int when { 0 };
        int date { 0 };
        QDate from, to;
        int size { 0 };
        int comparison { 0 };
        int kilobytes { 0 };
        QString type;
        bool system { true };
        bool hidden { false };
        bool below { true };
        bool isCaseSensitive { false };
        bool pictures { false }, music { false }, videos { false };
        bool opensWhen { false }, opensSize { false }, opensMore { false };
    } m_form;
    Page m_formPage { Page::Everything };
    SearchCriteria m_last;
    int m_found { 0 };
    QString m_lookingIn;
    QLabel* m_title { nullptr };
    QLabel* m_where { nullptr };
};

}
