Explorer Navigation Pane Hider
A Windows 11 Windhawk mod for managing File Explorer's navigation pane. Hide built-in and custom entries, keep Recycle Bin available only in the view that is using it, and style the hover and selected-row highlight.



Important compatibility notice: Quick Access pinning
Quick Access pinning is unreliable when Hide Home is enabled on affected Windows 11 25H2 builds. During a pin or unpin action, Explorer may briefly recreate the Home navigation row. The mod's normal cleanup pass can remove it again, causing a flash. The navigation-pane pinned-folder list may not refresh, and a newly pinned folder may not become available there even after reopening Explorer.

This behavior is the same whether the source is downloaded from GitHub or installed directly through Windhawk. Version 1.1.2 does not fix this limitation. For reliable Quick Access pin management, turn Hide Home off before adding or removing pins and keep Home visible when you need its pinned entries in the navigation pane.

Related investigation: Winhance issue #679.
Features
- Independent visibility controls for Home, Gallery, OneDrive, Recycle Bin, This PC, Network, Windows, Libraries, and Control Panel.
- Temporary Recycle Bin visibility while the relevant Explorer window or tab is displaying it.
- Localized labels for built-in navigation entries.
- Custom item filtering with exact, contains, and starts-with matching.
- Static rounded hover and selected-row highlights.
- Windows accent color or a custom RGB color, transparency, corner radius, height, and horizontal insets.
- Pinned-icon coverage without changing TreeView row dimensions.
Windhawk settings
Version 1.1.2 organizes the settings into three sections:
Section	Contents
01 · Navigation	Built-in item toggles, localized labels, and custom filters
02 · Appearance	Rounded highlight, color source, custom color, transparency, radius, height, and insets
03 · Performance	Navigation-tree scan interval and initial delay
Existing Windhawk setting paths are retained where applicable to avoid resetting saved preferences during the settings-layout update.
Installation
1. Download explorer-navigation-pane-hider-jsasay-1.1.2.wh.cpp from Releases.
2. Open Windhawk. Choose Create a new mod, or open your existing installation for editing.
3. Paste the complete .wh.cpp source into the editor.
4. Compile the mod and enable it.
5. Disable older copies of this mod so only one copy modifies Explorer's navigation tree.
The source declares required libraries using Windhawk's MinGW-compatible @compilerOptions metadata. It does not rely on MSVC-only #pragma comment(lib, ...) directives.
Updating an existing installation
Open the existing mod's source editor, replace the contents with the new .wh.cpp file, compile, and enable it. Existing setting paths for retained features remain unchanged.
Known behavior and limitations
Home and Quick Access
See the compatibility notice above. If you rely on the navigation pane's pinned folders, do not enable Hide Home on affected Windows 11 25H2 builds.
Recycle Bin
When Hide Recycle Bin is enabled, the entry is retained for the Explorer window or tab currently displaying Recycle Bin. In other Explorer navigation trees, it is removed during the normal scan.
Item labels
Matching is text-based. On non-English Windows installations, update the corresponding label under 01 · Navigation.
Highlight appearance
The highlight is static by design. Hovered and selected rows use the same rounded styling. The drawing changes do not resize TreeView rows or alter navigation item positions.
Reporting an issue
Please include:
- Mod version (shown in Windhawk).
- Windows edition, version, and OS build (winver).
- The relevant settings and exact steps to reproduce the issue.
- Windhawk log output or compiler errors, when available.
Use the Bug report form.
Notices
Maintained by jsasay. Required upstream attribution and third-party license notices are kept in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and in the source file.
License
MIT. See LICENSE and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
