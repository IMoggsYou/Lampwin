# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

# Keep the preview, page images and their manifest on the same revision.
param([string]$Snapshots = 'build/snapshots')
$ErrorActionPreference = 'Stop'
& python (Join-Path $PSScriptRoot 'compose.py') $Snapshots
if ($LASTEXITCODE) { throw 'Gallery generation failed. See docs/BUILDING.md for the required snapshots.' }
