// SPDX-License-Identifier: BSD-2-Clause
#include "Progress.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>

#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace Vitre::Backup {

namespace fs = std::filesystem;

static fs::path Directory()
{
    auto const* runtime = std::getenv("XDG_RUNTIME_DIR");
    return runtime && *runtime == '/' ? fs::path(runtime) : fs::temp_directory_path();
}
static fs::path Lock() { return Directory() / "vitre32-backup.lock"; }

fs::path Progress::File() { return Directory() / "vitre32-backup.ini"; }

std::optional<Progress> Progress::Load()
{
    auto const file = ConfigFile::Load(File());
    if (!file)
        return {};
    // It may have been killed, which its lock knows.
    int const fd = ::open(Lock().c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return {};
    bool const isFree = ::flock(fd, LOCK_SH | LOCK_NB) == 0;
    ::close(fd);
    if (isFree)
        return {};
    return Progress { file->GetInt("Progress", "Process").value_or(0), UnescapedText(file->Get("Progress", "What").value_or("")), file->GetInt("Progress", "Percent").value_or(0) };
}

void Progress::Save() const
{
    ConfigFile file;
    file.Set("Progress", "Process", std::to_string(process));
    file.Set("Progress", "What", EscapedText(what));
    file.Set("Progress", "Percent", std::to_string(percent));
    file.Save(File());
}

void Progress::Clear()
{
    std::error_code ec;
    fs::remove(File(), ec);
}

bool Progress::Stop()
{
    auto const now = Load();
    return now && now->process > 1 && ::kill(now->process, SIGTERM) == 0;
}

OnlyOneRun::OnlyOneRun()
    : m_fd(::open(Lock().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600))
{
    if (m_fd >= 0 && ::flock(m_fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

OnlyOneRun::~OnlyOneRun()
{
    if (m_fd >= 0)
        ::close(m_fd);
}

}
