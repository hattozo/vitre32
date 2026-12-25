// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCapture/Capture.h>
#include <LibVitreCapture/GraphicsMemory.h>
#include <LibVitreCapture/SharedImage.h>

#include <QElapsedTimer>
#include <QTimer>

struct pw_buffer;
struct pw_context;
struct pw_core;
struct pw_loop;
struct pw_stream;
struct spa_hook;
struct spa_pod;
struct wl_buffer;

namespace Vitre {

// The connection to PipeWire, run by Qt's event loop.
class PipeWire final : public QObject {
    Q_OBJECT
public:
    PipeWire();
    ~PipeWire() override;

    // Null if there is no PipeWire.
    pw_core* Core();

private:
    pw_loop* m_loop;
    pw_context* m_context;
    pw_core* m_core { nullptr };
};

// Offers the images of a Capture as a video source to other programs.
class Stream final : public QObject {
    Q_OBJECT
public:
    Stream(PipeWire&, CaptureDisplay&, bool isWindow, QString const& id, bool withCursor);
    ~Stream() override;

    std::uint32_t Node() const { return m_node; }
    QSize Size() const { return m_capture.Size(); }

Q_SIGNALS:
    void Ready();   // Node() is known
    void Stopped(); // the source is gone, or nothing works

private:
    struct Buffer {
        void* data;
        std::size_t size;
        wl_buffer* wayland; // null when converting
        std::unique_ptr<GraphicsImage> image {}; // in place of the others
    };

    void Constrained();
    void Connect();
    bool MustConvert() const;
    void OpenGraphicsMemory();
    void OfferFormats();
    std::vector<spa_pod const*> FormatParams(void* space, std::size_t size) const;
    // Settles on one of the modifiers that the other program can use.
    bool ChooseModifier(spa_pod const*, std::uint32_t spaFormat);
    void AddGraphicsBuffer(pw_buffer*);
    void FormatChosen(spa_pod const*);
    void AddBuffer(pw_buffer*);
    void RemoveBuffer(pw_buffer*);
    void SetStreaming(bool);
    void Next();
    void Copied(Capture::Result);
    void Send(pw_buffer*);
    void Repeat();

    PipeWire& m_pipeWire;
    CaptureDisplay& m_display;
    Capture m_capture;
    pw_stream* m_stream { nullptr };
    std::unique_ptr<spa_hook> m_hook;
    std::uint32_t m_node { 0 };

    // What both sides agreed on
    QSize m_size;
    std::uint32_t m_shmFormat { 0 };
    int m_stride { 0 };
    // Images stay on the graphics card if the other program can use them there.
    // Only that works for programs that draw with another card than the first.
    std::unique_ptr<GraphicsMemory> m_graphics;
    bool m_cardFails { false }; // its buffers live on until they are replaced
    bool m_onCard { false };
    std::uint64_t m_modifier { 0 };
    int m_planes { 1 };
    std::uint32_t m_chosenFormat { 0 }; // of SPA, while the modifier is offered
    int m_refused { 0 };                // buffers in a row that the compositor did
    // Where the images arrive if the other program can't read their format.
    std::unique_ptr<SharedImage> m_converted;

    bool m_streaming { false };
    pw_buffer* m_current { nullptr }; // being filled
    pw_buffer* m_last { nullptr };    // the image that was sent last
    std::uint64_t m_sequence { 0 };
    QTimer m_timer;
    QTimer m_repeatTimer;
    int m_repeats { 0 };
    QElapsedTimer m_lastFrame;
};

}
