# To the Future

![To the Future pinball table](screenshot.png)

A vertical Cybertruck pinball game built for rotated monitors and Omarchy. Powered by a 480 Hz sub-stepped C++/Qt Quick physics engine, live Omarchy theme & language support, an electro-jazz soundtrack inspired by Strauss (*Also sprach Zarathustra*) and Wagner (*Ride of the Valkyries*), custom audio drop-in overrides, and native 8BitDo / gamepad analog trigger + stick plunger + dual-motor rumble support.

## Story Progression & Scoring

Play classic 3-ball arcade pinball (with earnable Extra Balls and a persistent Top-10 High Score table) through a 5-chapter story loop:

1. **Mall Parking Lot** — Hit the Cybertruck Ramp or Left Orbit 3× to reach **88 MPH** (`+100,000`).
2. **1955 Town Square** — Clear the 3 Flux Drop Targets (`1-9-5`) and 8 Tesla Coil Pop Bumpers (`+150,000` & `2×` Playfield).
3. **Hover Chase** — Hit 4 Bully Standup Targets or Orbits (`+200,000`, Flux Kickback relit & Extra Ball).
4. **High School Dance** — Nail 3 **Upper-Flipper** cross-shots up the Cybertruck Steel Ramp (`+250,000` & opens Clock Tower Lock).
5. **Clock Tower 1.21 GW** — Lock the Clock Tower Saucer to unleash **3-Ball Multiball**! Score 3 Jackpots (`500,000 × Loop`) to ride the lightning **Back to the Present** (`+1,000,000 × Loop` Super Jackpot) and advance to **Loop 2** with a permanent multiplier boost.

Complete the top `F-L-X` rollover lanes (cycle them with the flippers) to build up to an `8×` End-of-Ball bonus multiplier, and chain Cybertruck Ramp / Orbit combos up to `5×`.

## Controls (Keyboard & 8BitDo Controller)

| Keyboard | 8BitDo / Gamepad | Action |
|---|---|---|
| `Z` / `Left Shift` / `Left` | `L2` (analog) / `L1` | Left Flipper (analog strength & speed on `L2`; shifts `F-L-X` left) |
| `/` / `Right Shift` / `Right` | `R2` (analog) / `R1` | Right & Extra Upper Flipper (analog strength & speed on `R2`; shifts `F-L-X` right) |
| `Space` (hold & release) | `Right Stick ↓` (pull & release) | Pull spring plunger & launch ball / Start Game |
| `X` / `.` / `Up` | `Left Stick` (any direction) / `D-Pad` | Nudge table in push direction (3 bumps trigger `TILT`) |
| `P` / `Esc` | `Start` | Pause / Resume |
| `F` / `F11` | — | Toggle Fullscreen (portrait monitor) |
| `M` / `N` / `R` | — | Mute Music / Mute SFX / Toggle Controller Rumble |
| `A` | — | Audio & Custom Soundtrack drop-in folder |
| `?` | — | Show or hide shortcuts overlay |
| `Q` | — | Quit (confirms if a game is active) |

## Custom Soundtrack & SFX Drop-In

Press `A` in-game or place any `.wav`, `.ogg`, `.mp3`, or `.flac` files in `~/.config/tothefuture/audio/` to override the built-in electro-jazz synth or mechanical SFX automatically:

- Music slots: `music_idle.*`, `music_play.*`, `music_multiball.*`
- SFX slots: `sfx_flipper.*`, `sfx_bumper.*`, `sfx_slingshot.*`, `sfx_rollover.*`, `sfx_target.*`, `sfx_ramp.*`, `sfx_saucer.*`, `sfx_lightning.*`, `sfx_launch.*`, `sfx_kickback.*`, `sfx_tilt.*`, `sfx_drain.*`, `sfx_fanfare.*`, `sfx_gameover.*`

## Build, Test & Install

```sh
./bin/build      # compiles build/tothefuture
./bin/test       # runs offscreen Qt Test suite
./bin/install    # builds & installs the Arch package into the Omarchy app launcher
```

## License

MIT — see [LICENSE](LICENSE).
