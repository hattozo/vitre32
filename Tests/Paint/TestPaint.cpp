// SPDX-License-Identifier: BSD-2-Clause
// Draws with the mouse, as a user does.
#include <PaintCanvas.h>
#include <PaintWindow.h>

#include <QFile>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>

using namespace Vitre;

class TestPaint final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    static constexpr int Border = 3;
    static QPoint At(int x, int y) { return { x + Border, y + Border }; }

    static void Send(PaintCanvas& canvas, QEvent::Type type, QPoint point, Qt::MouseButton button, Qt::KeyboardModifiers modifiers = {})
    {
        QMouseEvent event(type, point, canvas.mapToGlobal(point), type == QEvent::MouseMove ? Qt::NoButton : button, type == QEvent::MouseButtonRelease ? Qt::NoButton : button, modifiers);
        QApplication::sendEvent(&canvas, &event);
    }
    static void Drag(PaintCanvas& canvas, QPoint from, QPoint to, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = {})
    {
        Send(canvas, QEvent::MouseButtonPress, from, button, modifiers);
        Send(canvas, QEvent::MouseMove, to, button, modifiers);
        Send(canvas, QEvent::MouseButtonRelease, to, button, modifiers);
    }
    static int Count(QImage const& image, QColor const& color)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x)
                count += image.pixelColor(x, y) == color;
        }
        return count;
    }
    static void Reset(PaintCanvas& canvas)
    {
        canvas.SetPicture(Drawing::Resized({}, { 100, 80 }, Qt::white));
        canvas.SetColors(Qt::black, Qt::white);
        canvas.Options() = {};
    }

private Q_SLOTS:
    void initTestCase() { qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8()); }

    void drawsLines()
    {
        PaintCanvas canvas;
        Reset(canvas);
        canvas.SetTool(Tool::Pencil);
        Drag(canvas, At(10, 10), At(19, 10));
        QCOMPARE(Count(canvas.Picture(), Qt::black), 10);
        canvas.SetTool(Tool::Line);
        canvas.Options().line = 3;
        Drag(canvas, At(10, 30), At(29, 32), Qt::LeftButton, Qt::ShiftModifier); // straight
        QCOMPARE(canvas.Picture().pixelColor(20, 30), QColor(Qt::black));
        QCOMPARE(canvas.Picture().pixelColor(20, 31), QColor(Qt::black));
        QCOMPARE(canvas.Picture().pixelColor(20, 32), QColor(Qt::white));
        canvas.Undo();
        QCOMPARE(Count(canvas.Picture(), Qt::black), 10);
        canvas.Undo();
        QCOMPARE(Count(canvas.Picture(), Qt::black), 0);
        canvas.Redo();
        QCOMPARE(Count(canvas.Picture(), Qt::black), 10);
    }

    void drawsShapesAndFills()
    {
        PaintCanvas canvas;
        Reset(canvas);
        canvas.SetColors(Qt::red, Qt::blue);
        canvas.SetTool(Tool::Rectangle);
        Drag(canvas, At(30, 30), At(10, 10)); // from any corner
        QCOMPARE(Count(canvas.Picture(), Qt::red), 80);
        canvas.Options().fill = Drawing::Fill::OutlineAndFill;
        Drag(canvas, At(40, 10), At(60, 30));
        QCOMPARE(Count(canvas.Picture(), Qt::blue), 19 * 19);
        // Only inside of the lines
        canvas.SetTool(Tool::Fill);
        canvas.SetColors(Qt::green, Qt::blue);
        Drag(canvas, At(20, 20), At(20, 20));
        QCOMPARE(Count(canvas.Picture(), Qt::green), 19 * 19);
        // The right button uses the other color.
        Drag(canvas, At(20, 20), At(20, 20), Qt::RightButton);
        QCOMPARE(Count(canvas.Picture(), Qt::blue), 2 * 19 * 19);
    }

    void drawsCurvesAndPolygons()
    {
        PaintCanvas canvas;
        Reset(canvas);
        canvas.SetTool(Tool::Curve);
        Drag(canvas, At(10, 40), At(90, 40));
        Drag(canvas, At(50, 0), At(50, 0));
        QCOMPARE(Count(canvas.Picture(), Qt::black), 0); // not finished yet
        Drag(canvas, At(50, 0), At(50, 0));
        QVERIFY(Count(canvas.Picture(), Qt::black) > 80);
        QCOMPARE(canvas.Picture().pixelColor(50, 40), QColor(Qt::white));

        Reset(canvas);
        canvas.SetTool(Tool::Polygon);
        Drag(canvas, At(10, 10), At(50, 10));
        Drag(canvas, At(50, 50), At(50, 50));
        Drag(canvas, At(11, 11), At(11, 11)); // back at the start
        QCOMPARE(canvas.Picture().pixelColor(30, 10), QColor(Qt::black));
        QCOMPARE(canvas.Picture().pixelColor(50, 30), QColor(Qt::black));
        canvas.Undo();
        QCOMPARE(Count(canvas.Picture(), Qt::black), 0);
    }

    void drawsShapesOfWindows7()
    {
        PaintCanvas canvas;
        for (int shape = 0; shape < Drawing::OtherShapes; ++shape) {
            QRect const box(20, 30, 101, 81);
            auto const polygon = Drawing::OtherShape(shape, box);
            QVERIFY(polygon.size() > 2);
            QVERIFY(box.adjusted(-1, -1, 1, 1).contains(polygon.boundingRect().adjusted(0, 0, -1, -1)));
            Reset(canvas);
            canvas.Options().shape = shape;
            canvas.SetTool(Tool::Shape);
            Drag(canvas, { 20, 30 }, { 120, 110 });
            QVERIFY(canvas.CanUndo());
        }
        // Going over the same place again changes nothing more.
        QImage picture(80, 40, QImage::Format_RGB32);
        for (auto const texture : { Drawing::Texture::Crayon, Drawing::Texture::Marker, Drawing::Texture::Pencil }) {
            picture.fill(Qt::white);
            Drawing::Textured(picture, { 10, 20 }, { 60, 20 }, Qt::blue, texture, 16);
            auto const once = picture;
            QVERIFY(once.pixelColor(30, 20) != QColor(Qt::white) || once.pixelColor(31, 20) != QColor(Qt::white) || once.pixelColor(32, 21) != QColor(Qt::white));
            Drawing::Textured(picture, { 10, 20 }, { 60, 20 }, Qt::blue, texture, 16);
            QCOMPARE(picture, once);
        }
    }

    void erasesColors()
    {
        PaintCanvas canvas;
        Reset(canvas);
        auto picture = Drawing::Resized({}, { 100, 80 }, Qt::white);
        Drawing::Rectangle(picture, { 0, 0, 50, 80 }, Qt::red, Qt::red, Drawing::Fill::Solid, 1);
        Drawing::Rectangle(picture, { 50, 0, 50, 80 }, Qt::green, Qt::green, Drawing::Fill::Solid, 1);
        canvas.SetPicture(picture);
        canvas.SetTool(Tool::Eraser);
        canvas.SetColors(Qt::red, Qt::white);
        Drag(canvas, At(20, 40), At(80, 40), Qt::RightButton);
        QCOMPARE(Count(canvas.Picture(), Qt::green), 50 * 80); // only the red ones
        QVERIFY(Count(canvas.Picture(), Qt::red) < 50 * 80);
        Drag(canvas, At(20, 40), At(80, 40));
        QVERIFY(Count(canvas.Picture(), Qt::green) < 50 * 80);
    }

    void changesTheSizeOfTools()
    {
        PaintWindow window;
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto* canvas = window.findChild<PaintCanvas*>();
        QVERIFY(canvas);
        for (auto const tool : { Tool::Pencil, Tool::Brush, Tool::Eraser, Tool::Airbrush, Tool::Line, Tool::Ellipse }) {
            canvas->SetTool(tool);
            int const before = canvas->ToolSize();
            QTest::keyClick(&window, Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
            QTest::keyClick(&window, Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
            QCOMPARE(canvas->ToolSize(), before + 2);
            QTest::keyClick(&window, Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
            QCOMPARE(canvas->ToolSize(), before + 1);
            for (int i = 0; i < before + 5; ++i)
                QTest::keyClick(&window, Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
            QCOMPARE(canvas->ToolSize(), 1);
        }
        // And it really draws that way.
        Reset(*canvas);
        canvas->SetTool(Tool::Eraser);
        canvas->SetColors(Qt::black, Qt::red);
        canvas->SetToolSize(20);
        Drag(*canvas, At(40, 40), At(40, 40));
        QCOMPARE(Count(canvas->Picture(), Qt::red), 20 * 20);
        canvas->SetModified(false);
    }

    void movesSelections()
    {
        PaintCanvas canvas;
        Reset(canvas);
        auto picture = Drawing::Resized({}, { 100, 80 }, Qt::white);
        Drawing::Rectangle(picture, { 10, 10, 10, 10 }, Qt::red, Qt::red, Drawing::Fill::Solid, 1);
        canvas.SetPicture(picture);
        canvas.SetTool(Tool::Select);
        Drag(canvas, At(5, 5), At(24, 24));
        QVERIFY(canvas.HasSelection());
        QCOMPARE(canvas.Selection().size(), QSize(20, 20));
        Drag(canvas, At(15, 15), At(55, 45));
        QCOMPARE(canvas.Picture().pixelColor(15, 15), QColor(Qt::white));
        QCOMPARE(canvas.Picture().pixelColor(55, 45), QColor(Qt::red));
        QCOMPARE(Count(canvas.Picture(), Qt::red), 100);
        // With Ctrl, a copy stays.
        Drag(canvas, At(55, 45), At(80, 45), Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(Count(canvas.Picture(), Qt::red), 200);
        canvas.Undo();
        QCOMPARE(canvas.Picture(), picture);

        // Deleting leaves the background color, and undo brings it back.
        Drag(canvas, At(5, 5), At(24, 24));
        canvas.DeleteSelection();
        QCOMPARE(Count(canvas.Picture(), Qt::red), 0);
        canvas.Undo();
        QCOMPARE(canvas.Picture(), picture);

        // Only the selection is changed.
        Drag(canvas, At(10, 10), At(29, 19));
        canvas.ChangeSelected([](QImage const& image) { return image.flipped(Qt::Horizontal); });
        QCOMPARE(canvas.Picture().pixelColor(12, 12), QColor(Qt::white));
        QCOMPARE(canvas.Picture().pixelColor(27, 12), QColor(Qt::red));
        canvas.Finish();
        QVERIFY(!canvas.HasSelection());
        QCOMPARE(Count(canvas.Picture(), Qt::red), 100);
    }

    void writesText()
    {
        PaintCanvas canvas;
        Reset(canvas);
        canvas.show();
        canvas.SetColors(Qt::blue, Qt::white);
        canvas.SetTool(Tool::Text);
        Drag(canvas, At(10, 10), At(90, 40));
        auto* edit = canvas.findChild<QTextEdit*>();
        QVERIFY(edit);
        edit->setPlainText(QStringLiteral("IIII"));
        Drag(canvas, At(50, 70), At(50, 70)); // outside of it
        bool found = false;
        auto const picture = canvas.Picture();
        for (int y = 0; y < 80; ++y) {
            for (int x = 0; x < 100; ++x) {
                bool const drawn = picture.pixelColor(x, y) != QColor(Qt::white);
                found = found || drawn;
                QVERIFY(!drawn || QRect(10, 10, 81, 31).contains(x, y));
            }
        }
        QVERIFY(found);
    }

    void changesPictures()
    {
        QImage picture(4, 2, QImage::Format_RGB32);
        picture.fill(Qt::white);
        picture.setPixelColor(0, 0, Qt::red);
        auto const turned = Drawing::Rotated(picture, 90);
        QCOMPARE(turned.size(), QSize(2, 4));
        QCOMPARE(turned.pixelColor(1, 0), QColor(Qt::red));
        QCOMPARE(Drawing::Inverted(Drawing::Inverted(picture)), picture);
        QCOMPARE(Drawing::Stretched(picture, 200, 300).size(), QSize(8, 6));
        QCOMPARE(Drawing::Skewed(picture, 0, 0, Qt::black), picture);
        QCOMPARE(Drawing::Skewed(Drawing::Resized({}, { 10, 10 }, Qt::white), 45, 0, Qt::black).size(), QSize(20, 10));
        QCOMPARE(Count(Drawing::Skewed(Drawing::Resized({}, { 10, 10 }, Qt::white), -45, 30, Qt::black), Qt::white), 100);
    }

    void savesFiles_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("depth");
        QTest::newRow("png") << QStringLiteral("a.png") << 24;
        QTest::newRow("bitmap") << QStringLiteral("a.bmp") << 24;
        QTest::newRow("256 colors") << QStringLiteral("b.bmp") << 8;
        QTest::newRow("monochrome") << QStringLiteral("c.bmp") << 1;
    }

    void savesFiles()
    {
        QFETCH(QString, name);
        QFETCH(int, depth);
        PaintWindow window;
        auto& canvas = window.Picture();
        Reset(canvas);
        canvas.SetTool(Tool::Rectangle);
        Drag(canvas, At(10, 10), At(30, 30));
        QVERIFY(canvas.IsModified());
        auto const path = m_directory.filePath(name);
        QVERIFY(window.SaveTo(path, depth));
        QVERIFY(!canvas.IsModified());
        QImage const saved(path);
        QCOMPARE(saved.size(), QSize(100, 80));
        QCOMPARE(Count(saved.convertToFormat(QImage::Format_RGB32), Qt::black), 80);
        if (depth != 24)
            QCOMPARE(saved.depth(), depth);
        PaintWindow other;
        QVERIFY(other.Open(path));
        QCOMPARE(other.Picture().Picture(), canvas.Picture());
    }
};

QTEST_MAIN(TestPaint)
#include "TestPaint.moc"
