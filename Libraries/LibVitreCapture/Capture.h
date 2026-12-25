// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QSize>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <sys/types.h>

struct ext_foreign_toplevel_handle_v1;
struct ext_foreign_toplevel_image_capture_source_manager_v1;
struct ext_foreign_toplevel_list_v1;
struct ext_image_capture_source_v1;
struct ext_image_copy_capture_frame_v1;
struct ext_image_copy_capture_manager_v1;
struct ext_image_copy_capture_session_v1;
struct ext_output_image_capture_source_manager_v1;
struct wl_buffer;
struct wl_display;
struct wl_output;
struct wl_registry;
struct wl_shm;
struct zwp_linux_dmabuf_v1;

namespace Vitre {

// Something that can be shared: a screen or a window.
struct CaptureTarget {
    bool isWindow { false };
    QString id; // the screen's name, or the window's identifier
    QString title;
    QString appId;

    wl_output* output { nullptr };
    std::uint32_t outputName { 0 };
    ext_foreign_toplevel_handle_v1* window { nullptr };
    bool complete { false };
};

// A connection to the compositor of its own, so that nothing here depends on
// Qt's internals.
class CaptureDisplay final : public QObject {
    Q_OBJECT
public:
    CaptureDisplay();
    ~CaptureDisplay() override;

    // Whether the compositor can do it at all.
    bool IsUsable() const;
    std::vector<CaptureTarget const*> Targets() const;

    wl_shm* Shm() const { return m_shm; }
    zwp_linux_dmabuf_v1* Dmabuf() const { return m_dmabuf; } // may be null
    ext_image_copy_capture_manager_v1* CopyManager() const { return m_copyManager; }
    // Null if there is no such screen or window any more.
    ext_image_capture_source_v1* CreateSource(bool isWindow, QString const& id) const;
    // Requests are only sent with this.
    void Flush();

Q_SIGNALS:
    void TargetsChanged();

private:
    void Read();
    void Bind(wl_registry*, std::uint32_t name, char const* interface, std::uint32_t version);
    void Remove(CaptureTarget const*);
    void ListenToWindows();

    wl_display* m_display { nullptr };
    wl_registry* m_registry { nullptr };
    wl_shm* m_shm { nullptr };
    zwp_linux_dmabuf_v1* m_dmabuf { nullptr };
    ext_image_copy_capture_manager_v1* m_copyManager { nullptr };
    ext_output_image_capture_source_manager_v1* m_outputSources { nullptr };
    ext_foreign_toplevel_image_capture_source_manager_v1* m_windowSources { nullptr };
    ext_foreign_toplevel_list_v1* m_windowList { nullptr };
    std::vector<std::unique_ptr<CaptureTarget>> m_targets;
};

// Copies the images of one screen or window.
class Capture final : public QObject {
    Q_OBJECT
public:
    enum class Result { Ready, WrongBuffer, Failed };

    // A format for images in the memory of the graphics card.
    struct GraphicsFormat {
        std::uint32_t fourcc;
        std::vector<std::uint64_t> modifiers;
        bool operator==(GraphicsFormat const&) const = default;
    };

    Capture(CaptureDisplay&, bool isWindow, QString const& id, bool withCursor);
    ~Capture() override;

    bool IsValid() const { return m_session; }
    QSize Size() const { return m_size; }
    std::vector<std::uint32_t> const& ShmFormats() const { return m_formats; } // of wl_shm
    dev_t GraphicsDevice() const { return m_device; }
    std::vector<GraphicsFormat> const& GraphicsFormats() const { return m_graphicsFormats; } // empty when drawing without a card

    // Fills the buffer, once the image differs from the last one. Only one at
    // a time.
    void Copy(wl_buffer*, std::function<void(Result)>);
    // Gives up on Copy(), if it is still waiting.
    void Cancel();
    // Makes the next Copy() get an image even if nothing changes.
    void StartOver();

Q_SIGNALS:
    void ConstraintsChanged(); // size or formats
    void Stopped();            // for good

private:
    void CreateSession();
    void Finish(Result);

    CaptureDisplay& m_display;
    ext_image_capture_source_v1* m_source { nullptr };
    ext_image_copy_capture_session_v1* m_session { nullptr };
    bool m_withCursor;
    ext_image_copy_capture_frame_v1* m_frame { nullptr };
    std::function<void(Result)> m_done;
    QSize m_size;
    QSize m_newSize;
    std::vector<std::uint32_t> m_formats;
    std::vector<std::uint32_t> m_newFormats;
    dev_t m_device { 0 };
    std::vector<GraphicsFormat> m_graphicsFormats;
    std::vector<GraphicsFormat> m_newGraphicsFormats;
};

}
