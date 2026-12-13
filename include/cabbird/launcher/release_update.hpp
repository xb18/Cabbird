#pragma once

#include <abc/launcher/release_update.hpp>
#include <array>

namespace cabbird::launcher {
// The repository that publishes this launcher, and the asset its runtime ZIP is published as.
// Both are release data rather than translation: a translated repository name would point at a
// release that does not exist.
inline constexpr std::string_view kReleaseRepository{"CabbirdAP/Cabbird"};
inline constexpr std::string_view kReleasePageUrl{
    "https://github.com/CabbirdAP/Cabbird/releases/latest"};
inline constexpr std::string_view kReleaseRuntimeAssetSuffix{"-runtime.zip"};
inline constexpr std::wstring_view kLauncherExecutableName{L"CabbirdLauncher.exe"};
// Used only when the release notes do not publish a share link for that provider.
inline constexpr std::string_view kReleaseQuarkUrl{
    "https://pan.quark.cn/s/2f550768bf62?pwd=Yegd"};
inline constexpr std::string_view kReleaseBaiduUrl{
    "https://pan.baidu.com/s/1TsfvjgpcgGa0neNu1DlwUQ?pwd=24kt"};
// The release lookup and the package download both address github.com, which a restricted network
// may not reach at all. These mirrors take an absolute github.com URL behind their own host and
// forward it, so the same request can be asked through them. They carry the lookup only: the package
// itself is downloaded from the release's own address.
inline constexpr std::array<std::string_view, 5> kGithubProxyPrefixes{
    "https://v4.gh-proxy.org/",
    "https://gh-proxy.org/",
    "https://v6.gh-proxy.org/",
    "https://cdn.gh-proxy.org/",
    "https://axisnow.gh-proxy.org/",
};

using abc::launcher::ReleaseAsset;
using abc::launcher::ReleaseInfo;
using abc::launcher::ParseLatestRelease;
using abc::launcher::FindRuntimeAsset;
using abc::launcher::ReleaseComparison;
using abc::launcher::CompareRelease;
using abc::launcher::PackageCheck;
using abc::launcher::PackageVerification;
using abc::launcher::VerifyReleasePackage;
using abc::launcher::PublishResult;
using abc::launcher::PublishStagedRelease;
using abc::launcher::RemoveUpdateLeftovers;
}
