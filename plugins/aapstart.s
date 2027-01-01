; SPDX-License-Identifier: MIT
; Copyright (C) 2027 Ronny Krueger
;
; aapstart.s -- the beginning of a plugin for the Amiga. Link it first. AmiArca looks for
; these bytes; if somebody starts the plugin like a program, it ends at once.

        section CODE,code
        xref    _aap_plugin

        moveq   #-1,d0
        rts
        dc.b    'AAPL'
        dc.l    _aap_plugin

        end
