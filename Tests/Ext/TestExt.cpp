// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitre32Ext/AppletProvider.h>
#include <LibVitre32Ext/CompositorApi.h>
#include <LibVitre32Ext/ExtensionManifest.h>

using namespace Vitre32;

namespace {

struct FakeCompositor final : ICompositorApi {
    int actions { 0 };
    std::vector<WindowInfo> Windows() const override { return { WindowInfo { .id = 7, .title = "secret", .appId = {} } }; }
    bool ActivateWindow(std::uint64_t) override { return ++actions; }
    bool SetWindowMinimized(std::uint64_t, bool) override { return ++actions; }
    bool MoveWindowToWorkspace(std::uint64_t, int) override { return ++actions; }
    bool CloseWindow(std::uint64_t) override { return ++actions; }
    int WorkspaceCount() const override { return 4; }
    int CurrentWorkspace() const override { return 2; }
    bool SwitchToWorkspace(int) override { return ++actions; }
};

int TryEveryAction(ICompositorApi& api)
{
    return api.ActivateWindow(7) + api.SetWindowMinimized(7, true) + api.MoveWindowToWorkspace(7, 1)
        + api.CloseWindow(7) + api.SwitchToWorkspace(1);
}

std::optional<ExtensionManifest> Parse(std::string const& body, std::string& error)
{
    return ExtensionManifest::FromConfig(ConfigFile::Parse("[Extension]\n" + body), error);
}

}

TEST(NothingIsAllowedByDefault)
{
    FakeCompositor compositor;
    GuardedCompositorApi api(compositor, {});
    CHECK(api.Windows().empty());
    CHECK(api.WorkspaceCount() == 1 && api.CurrentWorkspace() == 0);
    CHECK(TryEveryAction(api) == 0);
    CHECK(compositor.actions == 0);
}

TEST(CapabilitiesAreSeparate)
{
    FakeCompositor compositor;
    GuardedCompositorApi reader(compositor, Capability::ReadWindows | Capability::ReadWorkspaces);
    CHECK(reader.Windows().size() == 1);
    CHECK(reader.WorkspaceCount() == 4 && reader.CurrentWorkspace() == 2);
    CHECK(TryEveryAction(reader) == 0);

    GuardedCompositorApi controller(compositor, Capability::ControlWindows);
    CHECK(controller.Windows().empty());
    CHECK(TryEveryAction(controller) == 4);
    GuardedCompositorApi switcher(compositor, Capability::SwitchWorkspaces);
    CHECK(TryEveryAction(switcher) == 1);
}

TEST(ManifestParses)
{
    std::string error;
    auto const manifest = Parse("Id=org.example.clock\nName=Clock\nApiVersion=1\nCapabilities=TaskbarApplets, ReadWindows\n", error);
    CHECK(manifest);
    CHECK(manifest && manifest->name == "Clock");
    CHECK(manifest && manifest->capabilities == (Capability::TaskbarApplets | Capability::ReadWindows));
    CHECK(Parse("Id=a\nApiVersion=1\n", error)->capabilities == Capabilities());
}

TEST(ManifestRejectsMistakes)
{
    std::string error;
    CHECK(!Parse("ApiVersion=1\n", error));
    CHECK(!Parse("Id=../evil\nApiVersion=1\n", error));
    CHECK(!Parse("Id=a/b\nApiVersion=1\n", error));
    CHECK(!Parse("Id=a\nApiVersion=2\n", error));
    CHECK(!Parse("Id=a\nApiVersion=1\nCapabilities=ReadWindows,Everything\n", error));
    CHECK(error == "unknown capability 'Everything'");
}
