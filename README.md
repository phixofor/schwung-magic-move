# Magic Move

A [Schwung](https://github.com/charlesvestal/schwung) tool for Ableton Move. Scan the code on Move's screen with your phone, tilt the phone, and the sound follows. There is no app to install.

> **Not yet tried on a real Move.** The module is tried on a computer, with Safari on an iPhone and with Chrome. Back up sets you care about first.

## Install

In Schwung Manager (`http://move.local:7700`), choose **Install Custom Module → From GitHub URL** and paste this repository's address. Then open Magic Move from Schwung's Tools menu.

Needs Schwung 1.11.0 or newer, and the phone on the same network as Move, with internet.

## Start

1. Scan the code on Move with your phone.
2. Press **Start** and allow motion. Chrome may also ask to reach devices on your network: allow that too.

## Play

| Do this | Effects | Theremin |
| --- | --- | --- |
| Tilt left or right | Muffled or thin | Low or high, two octaves |
| Lean away from you | Echo | Louder |
| Shake | Stutter, on the beat | |
| Hold level | Nothing at all | Silent |

- **Set the middle here** on the phone makes the way you hold it the level position.
- **Hold Shift** on Move to see Move's own screen, and press **Back** to leave. Everything else on Move works as usual.

## Good to know

- **It works on everything Move plays**, at the very end, so headphones are fine. When the phone is level, the sound is not changed at all.
- **The theremin** has a voice of its own. It leans towards the notes of your set's key, but you can slide anywhere in between.
- **It is not recorded.** Move's sampling and Schwung's skipback hear the sound before Magic Move.
- **If the phone is locked or loses the network**, the sound goes back to normal after a second.
- **With Schwung's Move->Schwung audio routing on**, the theremin is quieter than it should be, because the volume knob counts twice.
- **What you do stays on your network.** The page itself comes from GitHub, but it has no server behind it: the phone talks straight to Move.
- **Anyone on your network** can connect while Magic Move is open. All they can do is what you can: tilt.
- **Leave with Back.** Shift + volume + Back puts a tool aside without telling it, and then Schwung's shortcuts on the track buttons stay off until you have opened and left Magic Move again.
- **Two phones at once:** the one that started last plays. When it stops, the other one takes over.
- **Guest networks** often keep devices apart. Then the phone doesn't find Move.

## Build it yourself

You need a C compiler, Node, Python, curl, Chrome and Schwung's sources.

```sh
pip install ziglang==0.13.0
npm install --prefix ../playwright playwright-core@1.62.1
git clone --depth 1 --branch v1.11.0 https://github.com/charlesvestal/schwung ../schwung
NODE_PATH=../playwright/node_modules CHROME=$(which google-chrome) ./build.sh ../schwung/src/
```

`build.sh` fetches Mbed TLS and checks it, builds for Move, tests everything and packs `magic-move-module.tar.gz`.

For a copy of your own, put `docs/` on GitHub Pages (source: GitHub Actions) and its address in `PAGE` in `magic-move/ui.js`. It must stay so short that the code fits the screen: 53 characters with the address of Move.

To release, set `version` in `magic-move/module.json` and push a tag with the same number, such as `v0.1.0`. GitHub builds, tests, attaches the package, updates `release.json` and puts the page on the web. To update only the page, run the same workflow by hand.

All installed Magic Moves use the same page. If you change its port, certificate or kind of message, put the new page at another address, or the old ones stop working.

## How it works

- `docs/index.html`: the page, on GitHub Pages. Browsers give motion only to pages with a real certificate, and a Move on your network can't have one.
- `src/rtc.h`: the module's end of the connection, just enough WebRTC for one small message each way, in a thread of its own. The page knows its certificate beforehand and the code holds its address, so no server has to introduce them.
- `src/fx.h`: the filter, the echo, the stutter and the theremin.
- `magic-move/ui.js`: the screen with the code.
- `tests/`: the sound measured, the page in a real browser, by itself and against the real module, broken packets, the screen drawn.

## Credits

[Mbed TLS](https://github.com/Mbed-TLS/mbedtls) does the encryption, Apache-2.0 (see `magic-move/LICENSE-mbedtls`). How a tool can share Move is from [SHMOVE](https://github.com/ClownBaby420/schwung-shmove) by clownbaby, MIT (see `magic-move/LICENSE-shmove`). The headers in `src/host/` and the drawing of the code are from Schwung, © Charles Vestal, MIT (see `magic-move/LICENSE-schwung`).

MIT license.
