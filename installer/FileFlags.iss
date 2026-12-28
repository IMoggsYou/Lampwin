; SPDX-License-Identifier: GPL-3.0-or-later
; MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

; Build directories and fresh checkouts give the same files different timestamps.
; Older Inno versions still build the installer with their original file rules.
#if PREPROCVER >= 0x06060100
  #define PayloadFlags "ignoreversion notimestamp"
#else
  #define PayloadFlags "ignoreversion"
#endif
