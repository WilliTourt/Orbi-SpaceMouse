# Orbi Adobe integrations

These UXP plugins read axis input from Orbi Studio over loopback HTTP at `localhost:29470`. The WebSocket bridge switch in Studio controls this listener.

Build the packages from the `software` directory with `powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\package-adobe.ps1`. The Studio installer also includes both packages. In Application Integrations, choose Install / Repair, restart the host, and enable the WebSocket bridge. Studio extracts the Photoshop bundle into the selected Photoshop installation's `Plug-ins` directory. For Premiere, Studio installs the bundle into the current user's `%APPDATA%\Adobe\UXP\Plugins\External` directory. Use Remove Integration to remove the corresponding Orbi files.

## Photoshop

Install `Orbi-Photoshop.ccx` for Photoshop 25.0 or later. Open Orbi Navigation and enable it with a test image open. Z controls the rate of continuous view zoom through `setPanZoom`. The zoom speed slider scales that rate.

## Premiere Pro

In Studio, install the Premiere Pro integration for Premiere Pro 25.6 or later. Restart Premiere, open a sequence, and select Window → UXP Plugins → Orbi Premiere Navigation → Orbi Navigation. The panel starts with navigation enabled. X moves the playhead by whole sequence frames at up to 600 frames per second. Y scrolls the tracks and Z zooms the timeline. For Y and Z, keep the mouse over the timeline's clip area. Y uses Ctrl + wheel and Z uses Alt + wheel. The plugin menu also contains enable and disable commands.

The local installation method requires verification in the respective Adobe hosts. Studio reports file deployment and host compatibility.
