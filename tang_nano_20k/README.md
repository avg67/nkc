# NKC System on Chip für Tang-Nano

## FPGA-Files:
- NKC_68k_PS2_KEYB_PCB.fs
   - NKC SOC mit 10MHz 68000 (16 bit) CPU, GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SPI (SD-Card), Ser, I2C, Reset-Info
     sowie externen I/O-BUS (3 WS) für PCB von UWE
- NKC_Z80_PS2_KEYB_PCB.fs
   - NKC SOC mit 8MHz Z80 CPU, GDP64HS, Timer, PS/2-Keyboard, I2C, Sound, SDIO SD-Card Interface, Ser
     FLOMON20170501, ZEAT Roms sowie externen I/O-BUS für PCB von UWE
- NKC_Z80_PS2_KEYB_ADD_ROMS_PCB.fs
   - NKC SOC mit 8MHz Z80 CPU, GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SDIO SD-Card Interface, Ser
     FLOMON20170501, ZEAT, GP, GOSI, BASIC, EZASS Roms sowie externen I/O-BUS für PCB von UWE
- GDP64HS_FPGA_PCB.fs
   - Bus-Slave mit GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SPI (SD-Card), Ser
     für PCB von UWE
- GDP64HS_FPGA_NUR_GDP_PCB.fs
   - Bus-Slave nur mit GDP64HS
     für PCB von UWE
-  NKC_68k_FAST_PS2_KEYB_PCB.fs
   - NKC SOC mit 40MHz 68000 (16 bit) CPU, GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SPI (SD-Card), Ser, Reset-Info
     sowie externen I/O-BUS (3 WS) für PCB von UWE
     Weiters ist ein I2C-Master am PS2 Port der Maus angeschlossen. Diese wird ausgeschaltet wenn das I2C interface eingeschaltet wird.
     Achtung: SDA/SCL-Pins sind vertauscht um Kompatiblität mit EDID herzustellen.
- NKC_68020_PS2_KEYB_PCB.fs
   - NKC SOC mit 40MHz 68020 (32 bit) CPU, GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SPI (SD-Card), Ser
     sowie externen I/O-BUS (3 WS) für PCB von UWE
     Achtung: Vorab-Test-Version, Instruction-set des 68020 nicht zu 100% implementiert (CALLM, RETM fehlen)
- NKC_68020_I2C_PS2_KEYB_PCB.fs
   - NKC SOC mit 40MHz 68020 (32 bit) CPU, GDP64HS, Timer, PS/2-Keyboard und Maus, Sound, SPI (SD-Card), Ser, Reset-Info
     sowie externen I/O-BUS (3 WS) für PCB von UWE
     Weiters ist ein I2C-Master am PS2 Port der Maus angeschlossen. Diese wird ausgeschaltet wenn das I2C interface eingeschaltet wird.
     
     Dokumentation des I2C siehe https://github.com/avg67/nkc/blob/main/tang_nano_20k/doc/i2c.pdf
- NKC_68020_I2C_EDID_PS2_KEYB_PCB.fs
   - Wie NKC_68020_I2C_PS2_KEYB_PCB.fs aber mit dem Unterschied dass beim I2C-Interface (Mouse PS/2-Port) die SDA/SCL-Pins vertauscht sind.
     Dadurch kann das HDMI-EDID (Electronic Display Information Data) abgefragt werden (https://ez.analog.com/video/w/documents/18368/edid-extended-display-identification-data).
     Aus dem EDID-Interface (welches eigentlich ein I2C-Interface ist) kann man herauslesen welcher Bildschirm mit welchen Auflösungen und Wiederholfrequenzen etc. angeschlossen ist.
     Das ist eigentlich der Weg mit dem jeder PC den angeschlossenen Bildschirm identifiziert und sich darauf einstellt.
     
     Auf I/O-Addresse 0xFF (0xFFFFFFFF*2 beim 68k) gibt es nun das Reset-Info Register.
     - Bit 0=1: Letzter Reset war ein Power-On Reset. Dieses Bit kann durch schreiben von 0x01 auf dieses Register gelöscht werden.
- NKC_68020_CACHE_I2C_EDID_PS2_KEYB_PCB.fs
   - Wie NKC_68020_I2C_EDID_PS2_KEYB_PCB jedoch mit einem 2 kByte 2-fach assoziativen unified cache
     Dadurch signifikant höhere Geschwindigkeit der CPU (>90%)
     Sowie RAW-Mode für PS/2 Keyboard
-  NKC_68k_CACHE_FAST_PS2_KEYB_PCB.fs
   - Wie NKC_68k_FAST_PS2_KEYB_PCB jedoch mit einem 2 kByte 2-fach assoziativen unified cache
     Dadurch signifikant höhere Geschwindigkeit der CPU (>90%) und ~7MB RAM
     Sowie RAW-Mode für PS/2 Keyboard
-  NKC_68k_ETH_CACHE_MUX_BUS.fs
   - Wie NKC_68020_PS2_KEYB_PCB jedoch mit gemultiplexten ext. Bus (Addresslatch) und 100Mbit internen Ethernet MAC (inkl. DMA) für neue Platine
     https://nkcforum.de/forumdrc/index.php?mode=viewthread&forum_id=1&thread=194&z=last#post712   
     Es ist ein externer LAN8720 Ethernet Phy notwendig
     Sowie USB-Keyboard interface via Kompanion uC (M0S_dock)
*****************************
## CPU-Zugriff auf GDP-Video-RAM:

Beim NKC-SOC (mit integrierter CPU) ist der volle GDP-Videoram in den CPU-Adressraum gemappt.
1MB RAM, GP7.10R6 intern @ 0x1D0000, 64kB GP-Ram @ 0x1E0000, Video-RAM in CPU-Adressraum @ 0x800000 (256kB per page)

- PAGE0: 0x800000 -  0x83FFFF

- PAGE2: 0x840000 -  0x87FFFF

- PAGE3: 0x880000 -  0x8BFFFF

- PAGE4: 0x8C0000 -  0x8FFFFF

Jede Page 512x512 - 8bit/Pixel

## PS/2 RAW-Modus: Kurzbeschreibung

Register (68000-Adressen)

$FFFFFED4 (Port 0x6A), lesen = Status:
- b7 Byte empfangen
- b6 Senden läuft
- b5 Sendefehler
- b4 Paritätsfehler
- b3 FIFO-Überlauf
- b2 Timeout
- b1 Umschalten läuft
- b0 Modus (1 = RAW)
- b5..b2 werden durch Lesen gelöscht.

$FFFFFED4, schreiben = Steuerung:
- b0 Modus (0 = ASCII, 1 = RAW)
- b2 Interrupt bei Empfang ein
- b7 FIFO löschen

$FFFFFED6 (Port 0x6B):
- lesen = nächstes Byte von der Tastatur
- schreiben = Byte an die Tastatur

Einschalten

- $01 ? $FFFFFED4 schreiben.
- Warten, bis Status b1 = 0 und b0 = 1 ist.

Empfangen

- Status b7 abfragen, dann $FFFFFED6 lesen. Das Lesen entfernt das Byte aus dem FIFO.
Codes nach Scancode-Set 2:
- Make: z. B. 1C für A
- Break: F0 1C
- erweiterte Tasten: E0 xx bzw. E0 F0 xx
- Das FIFO fasst 16 Bytes. Ist es voll, hält die Tastatur ihre Bytes zurück, es geht nichts verloren.
- Optional Interrupt: Steuerung $05, Level-5-Autovektor gemeinsam mit Timer und serieller Schnittstelle. Bit 7 des Status zeigt, ob die Tastatur der Auslöser war.

Senden (Kommandos an die Tastatur)

1. Warten, bis Status b6 = 0 ist.
2. Byte auf $FFFFFED6 schreiben.
3. Antwort aus dem FIFO lesen:
- FA = OK
- FE = dasselbe Byte erneut senden
4. Bei Kommandos mit Parameter (ED xx LEDs, F3 xx Wiederholrate, F0 xx Scancode-Set) den Parameter erst nach dem FA senden.
5. Weitere Kommandos: EE Echo, F2 Kennung lesen, F4/F5 Tastatur ein/aus, FF Reset (Antwort FA AA).

Ausschalten

- $00 ? $FFFFFED4 schreiben.
- Warten, bis Status b1 = 0 und b0 = 0 ist.
- Der FPGA initialisiert die Tastatur neu (Wiederholrate, Freigabe, LEDs). Caps- und NumLock sind danach aus.
- Hat die Firmware vorher ein anderes Scancode-Set gewählt, muss sie zuerst wieder Set 2 einstellen.

Hinweise

Im RAW-Modus:
- kein NKC-Code auf 0x68 (meldet immer "keine Taste"). Also nicht vergessen beim beenden eines Programms das den RAW-Mode benutzt zurück zu schalten auf den ASCII-Mode. Ansonsten geht nichts mehr!
- kein Reset über Ctrl+Alt+Del oder Ctrl+ESC
- Nach CPU-Reset ist immer der ASCII-Modus aktiv; alte Software merkt also nichts.
- Ohne Tastatur bricht ein Sendevorgang nach etwa 26 ms ab (Status b2).
- Beispielprogramm: C:RAWTEST.ASM (auf SD-Card image)

## GDP Zeichengenerator Kantenglättung, 256 Farben Mode
- GDP Register $FFFFFEFE (Port $7F) 
   - b0 (0=256x512 mit 16 Farben, 1=512x512 mit 256 Farben)
   - b1 (0=Zeichen-Kantenglättung aus, 1= Kanetenglättung ein nur für CSIZE>1)