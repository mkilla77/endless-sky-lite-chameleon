ENDLESS SKY LITE, HUMAN SPACE
for the Turbo Chameleon 64 V2, core "eslite"

This is a changed version of Endless Sky 0.11.4 (https://endless-sky.github.io),
made in December 2026 to run on a small computer inside the Chameleon's chip.
It is not made or supported by the Endless Sky team. Please do not report
its faults to them.

What was changed:
- Human space only. The alien regions are left out.
- Pictures are half as large and have 256 colours each.
- Sounds, but no music.
- At 24 ships in a star system no new traffic arrives. If big fights are slow:
  Preferences, Settings, "Most ships in a system": 18 or 12. Arriving
  groups, fighters from carriers and mission ships can go over it.
- If systems full of asteroids are slow: "Asteroid fields", on the same page:
  "mineable only" or "off". Without them: no mining, no cover from shots.
- No plugins, no frame blending, no motion blur of ships.
- Settings that do nothing on the Chameleon are dark grey and say N/A.
- Saved games lie in one file on this card, see below.

Who made the game, its pictures and its sounds: CREDITS.TXT, COPYRIGHT.TXT.
The program is free software: GNU General Public License 3, LICENSE.TXT.
Most pictures: Creative Commons BY-SA 4.0. The changed pictures in ART.PAK are
under the same licence as the originals they were made from.

SAVED GAMES
  All pilots and settings are kept in the file ESLITE/SAVES.DAT. The game writes
  only to this file. With the core eslite_a5 or a later one it also gives the
  file the date and time of the save, from the Chameleon's clock (set it in the
  Chameleon's menu). Nothing else on this card is ever changed.
  FIRST TIME: copy the empty SAVES.DAT into the folder ESLITE, ONCE. Never copy
  the empty file again later: it would replace your pilots.
  The game saves by itself when you land, when you take off, when you open the
  menu (Esc) on a planet and when you change a setting. After Esc on a planet
  you can switch the power off. A flight is not saved.
  If the power fails while it saves, the save before that one is used. Better
  leave the power on until it has saved; that takes less than half a second.
  BACKUP: copy SAVES.DAT to your PC. To go back, copy it to the card again.
  Without this file the game runs too, but the pilots are lost at power-off.
  "THE CARD HAS CRASHED": leave the Chameleon on, take the card out, wait five
  seconds and put it in again. The game then saves by itself. If it happens
  again, use another card (FAT32) and copy everything to it, SAVES.DAT too.
  The title menu says at the bottom left whether pilots are saved.

KEYS (PC keyboard; mouse in all menus)
  arrows      turn, thrust, turn around      Tab    fire
  Q           fire missiles                  W      choose missiles
  L           land                           M      star map
  J           jump                           P      pause
  N / R       next ship / nearest enemy      T      talk
  B / S       board / scan                   I      your ships and cargo
  D           depart (on a planet)           Esc    menu, back
  Quit in the title menu: restarts the Chameleon with its C64 core (F11 menu).
C64 KEYBOARD: CTRL = fire, arrow left or RUN/STOP = Esc, CLR/HOME = Home
JOYSTICK OR PAD (ports 2 to 4)
  stick       turn, thrust, reverse
  button 1    fire              button 2   missiles, when you let it go
  button 3    stop the ship
  Hold button 2 and push the stick:
    up        jump              down       land
    left      nearest enemy     right      star map
  In menus the stick moves the pointer, button 1 clicks, button 2 = Esc,
  button 3 = Return.
  To change all this: Preferences, then J. The line "Pressed" there shows what
  the Chameleon sees.
  Mega Drive pads: B is button 1, C is button 2; the docking station cannot
  read the others. Buttons 2 and 3 of a joystick must connect their pins
  (9 and 5) to ground, as on the Amiga; sticks wired to +5V for the C64 do not
  work there. See https://wiki.icomp.de/wiki/DB9-Joystick
