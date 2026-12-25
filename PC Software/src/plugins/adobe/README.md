# Orbi Adobe integrations

These UXP plugins receive axis input from Orbi Studio over its local WebSocket bridge on `127.0.0.1:29470/eda`.

Build the packages from the `software` directory with `powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\package-adobe.ps1`. The Studio installer also includes both packages. In Application Integrations, choose Install / Repair, restart the host, and enable the WebSocket bridge. Studio extracts the Photoshop bundle into the selected Photoshop installation's `Plug-ins` directory. For Premiere, Studio installs the bundle into the current user's `%APPDATA%\Adobe\UXP\Plugins\External` directory. Use Remove Integration to remove the corresponding Orbi files.

## Photoshop

Install `Orbi-Photoshop.ccx` for Photoshop 25.0 or later. Open Orbi Navigation and enable it with a test image open. Z controls the rate of continuous view zoom through `setPanZoom`. The zoom speed slider scales that rate.

## Premiere Pro

Install `Orbi-Premiere-Pro.ccx` for Premiere Pro 25.6 or later. Select a sequence and enable the Orbi Navigation panel. X tests playback-head positioning through `Sequence.setPlayerPosition`. Timeline scrolling and zoom are pending.

The local installation method requires verification in the respective Adobe hosts. Studio reports file deployment and host compatibility.
