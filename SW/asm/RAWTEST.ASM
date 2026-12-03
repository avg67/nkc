; RAWTEST: Test des PS/2 RAW-Modus der Tang Nano SoC (Ports $6A/$6B)
; Alle Bytes der Tastatur (Make-/Break-Codes, Antworten) werden hexadezimal
; ausgegeben, 16 pro Zeile. Fehlerbits des Status werden als [St:xx] angezeigt.
; Tasten:  ESC = Ende (zurueck in den ASCII-Modus)
;          L   = LEDs weiterschalten (ED xx, Parameter erst nach dem FA)
;          E   = Echo (EE)
; Assemblieren unter JADOS: ass rawtest.asm, Start: rawtest

cpu      equ 2
kbd_ctrl equ $ffffff6a*cpu      ; Lesen: Status, Schreiben: Steuerung
kbd_data equ $ffffff6b*cpu      ; Lesen: Byte von, Schreiben: Byte an die Tastatur

start:
        moveq #!clrscreen,d7
        trap #1
        lea title(pc),a3
        bsr print
        move.b #$01,kbd_ctrl.w  ; RAW-Modus einschalten
        move.w #$ffff,d1
mode1:  move.b kbd_ctrl.w,d0
        and.b #$03,d0           ; b1 Umschalten laeuft, b0 Modus
        cmp.b #$01,d0
        beq.s rawok
        dbra d1,mode1
        lea errmode(pc),a3
        bsr print
        bra quit

rawok:
        moveq #0,d3             ; Bytes in der aktuellen Zeile
        moveq #0,d4             ; zuletzt empfangenes Byte
        moveq #0,d5             ; Bit 8: Parameter fuer ED wartet auf FA
        moveq #0,d6             ; LED-Zustand
loop:
        move.b kbd_ctrl.w,d0    ; Status lesen (loescht die Fehlerbits)
        move.b d0,d1
        and.b #$3c,d1           ; b5 TX-Fehler, b4 Paritaet, b3 Ueberlauf, b2 Timeout
        beq.s noerr
        move.b d0,d2
        lea sttxt(pc),a3
        bsr print
        move.b d2,d0
        bsr hex2
        lea sttxt2(pc),a3
        bsr print
        move.b d2,d0
noerr:
        btst #7,d0              ; Byte da?
        beq.s loop
        move.b d4,d2            ; vorheriges Byte
        move.b kbd_data.w,d4
        move.b d4,d0
        bsr hexout
        cmp.b #$f0,d2           ; Break-Code: keine Aktion
        beq.s loop
        cmp.b #$e0,d2           ; erweiterte Taste: keine Aktion
        beq.s loop
        cmp.b #$fa,d4           ; ACK: wartet ein Parameter?
        bne.s nofa
        btst #8,d5
        beq.s loop
        move.b d5,d0
        moveq #0,d5
        bsr send                ; LED-Wert senden
        bra.s loop
nofa:
        cmp.b #$76,d4           ; ESC
        beq.s quit
        cmp.b #$4b,d4           ; L: LEDs weiterschalten
        bne.s nol
        addq.b #1,d6
        and.b #7,d6
        move.w d6,d5
        or.w #$100,d5           ; Parameter merken, wird nach dem FA gesendet
        move.b #$ed,d0
        bsr send
        bra.s loop
nol:
        cmp.b #$24,d4           ; E: Echo
        bne loop
        move.b #$ee,d0
        bsr send
        bra loop

quit:
        move.b #$00,kbd_ctrl.w  ; zurueck in den ASCII-Modus
        move.w #$ffff,d1
mode2:  move.b kbd_ctrl.w,d0
        and.b #$03,d0
        beq.s mode3
        dbra d1,mode2
mode3:  lea bye(pc),a3
        bsr print
        rts

; Byte d0 an die Tastatur senden, vorher warten bis der Sendepfad frei ist
send:
        move.w #$ffff,d1
send1:  btst #6,kbd_ctrl.w      ; TX busy?
        beq.s send2
        dbra d1,send1
send2:  move.b d0,kbd_data.w
        rts

; Byte d0 hexadezimal mit Leerzeichen ausgeben, 16 pro Zeile
hexout:
        bsr hex2
        moveq #' ',d0
        moveq #!co,d7
        trap #1
        addq.b #1,d3
        cmp.b #16,d3
        bne.s hexo1
        moveq #0,d3
        moveq #!crlf,d7
        trap #1
hexo1:  rts

; Byte d0 als 2 Hexziffern ausgeben
hex2:
        lea buffer(pc),a0
        moveq #!print2x,d7
        trap #1
        lea buffer(pc),a3

; nullterminierten Text ab a3 ausgeben
print:
        move.b (a3)+,d0
        beq.s print1
        moveq #!co,d7
        trap #1
        bra.s print
print1: rts

title:  dc.b 'PS/2 RAW-Modus Test (Ports $6A/$6B)',13,10
        dc.b 'ESC = Ende, L = LEDs, E = Echo',13,10,13,10,0
errmode: dc.b 'RAW-Modus nicht verfuegbar!',13,10,0
sttxt:  dc.b '[St:',0
sttxt2: dc.b '] ',0
bye:    dc.b 13,10,'ASCII-Modus',13,10,0
buffer: ds.b 4
