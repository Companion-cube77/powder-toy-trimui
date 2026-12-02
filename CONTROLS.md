# Powder Toy on Trimui Smart Pro (muOS) - controls

"A/B/X/Y" are the buttons muOS reports as A/B/X/Y (it follows the labels printed on the device).
Every key from the Powder Toy readme is reachable.

## Cursor
| Input | Action |
|---|---|
| Left stick | Coarse cursor. Quadratic response: gentle push = slow and precise, full push = fast |
| Right stick | Fine cursor (about 1/7 the speed) for pixel-exact placement |
| On-screen arrow | Drawn by the shim so you can always see the pointer |

## Base layer
| Input | Action |
|---|---|
| A | Left click (draw) |
| B | Right click (secondary element / erase) |
| X | Middle click (sample element) |
| Y | Space (pause) |
| L1 / R1 | Brush smaller / bigger (hold to repeat) |
| D-pad Up | Tab (brush shape) |
| D-pad Down | F (step one frame) |
| D-pad Left / Right | Previous / next view mode (0-9) |
| Select | E (element search) |
| Menu | Esc |
| Start (tap) | Toggle text-entry mode |

## Modifier buttons (real Ctrl / Shift key events)
| Hold | Effect |
|---|---|
| L2 | Ctrl. L2+A = rectangle. L2+L1/R1 = Ctrl+wheel (vertical brush size) |
| R2 | Shift. R2+A = line. R2+L1/R1 = Shift+wheel (horizontal brush size) |

With L2 held (Ctrl): 
| Input | Action |
|---|---|
| Y / X | Undo (Ctrl+Z) / Redo (Ctrl+Y) |
| D-pad Down / Up | Copy (Ctrl+C) / Paste (Ctrl+V) |
| B | Cut (Ctrl+X) |
| D-pad Left | Decorations on/off (Ctrl+B) |
| D-pad Right | Cycle edge modes (Ctrl+E) |

## L2 + R2 held together: view and simulation layer
| Input | Action |
|---|---|
| A | Z (zoom, hold) |
| B | G (grid size up) |
| X | H (show/hide HUD) |
| Y | D (debug) |
| D-pad Up / Down | Y (air mode) / W (gravity mode) |
| D-pad Left / Right | U (ambient heat) / N (Newtonian gravity) |
| L1 | = (reset pressure and velocity) |
| R1 | I (invert pressure/velocity view) |
| Select | Ctrl+= (reset electricity) |

## Start held: files and paste tools
| Input | Action |
|---|---|
| A / B | S (save stamp) / L (load last stamp) |
| X | K (stamp library) |
| Y | P (screenshot) |
| D-pad Up | B (decoration editor) |
| D-pad Down | Backtick (console) |
| D-pad Left | Shift+G (grid size down) |
| D-pad Right | R (rotate pasted stamp) |
| L1 / R1 | Shift+R / Ctrl+Shift+R (mirror horizontal / vertical) |
| Select | F11 (fullscreen) |

## Text-entry mode (save names, search, console, dialogs)
Tap Start to enter or leave. The dot in the top-right corner is green while it is on. Click into the text box first (leave the mode, click, re-enter). Sticks still move the cursor.

| Input | Action |
|---|---|
| D-pad Up / Down | Cycle the current character: a-z, 0-9, space, - _ . |
| D-pad Right | Accept the character and start the next one |
| D-pad Left | Backspace |
| X | Space |
| L1 | Toggle UPPER / lower case |
| A | Enter / OK |
| B | Escape / cancel |

## Mode dot (top-right)
Green = text entry, yellow = Start layer, cyan = L2+R2 layer, red = Ctrl (L2), orange = Shift (R2).

## Tuning (edit mux_launch.sh)
`TPTPAD_SPEED` (0.8), `TPTPAD_FINE` (0.12), `TPTPAD_DEAD` (0.12), `TPTPAD_DEBUG=1` (log to data/last-run.log), `TPTPAD_NOCURSOR=1`.
