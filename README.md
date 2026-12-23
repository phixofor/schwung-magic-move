# Magic Move

A [Schwung](https://github.com/charlesvestal/schwung) tool for Ableton Move. Scan the code on Move's screen with your phone, tilt the phone, and the sound follows. There is no app to install.

> **Not yet tried on a real Move.** The page is tried on an iPhone, the module on a computer. Back up sets you care about first.

## Install

In Schwung Manager (`http://move.local:7700`), upload `magic-move-module.tar.gz`. Then open Magic Move from Schwung's Tools menu.

Needs Schwung 1.11.0 or newer, and the phone on the same network as Move.

## Start

1. Scan the code on Move with your phone.
2. The browser warns that it doesn't know the certificate. Choose to visit the page anyway: your Move made the certificate itself. It asks once for each address Move has.
3. Press **Start** and allow motion.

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
- **Anyone on your network** can open the page while Magic Move is open. All they can do is what you can: tilt.

## Try it without a Move

`./try.py YOUR_COMPUTERS_ADDRESS` serves the same page. The phone then plays a loop by itself to try it on.

## Build it yourself

You need a C compiler, Node, Python, curl and Schwung's sources.

```sh
pip install ziglang==0.13.0
git clone --depth 1 --branch v1.11.0 https://github.com/charlesvestal/schwung ../schwung
./build.sh ../schwung/src/
```

`build.sh` fetches Mbed TLS and checks it, builds for Move, tests everything and packs `magic-move-module.tar.gz`.

To release, set `version` in `magic-move/module.json` and push a tag with the same number, such as `v0.1.0`. GitHub builds, tests, attaches the package and updates `release.json`.

## How it works

- `magic-move/page.html`: the page. Browsers give motion only to pages that came over HTTPS, which is why there is a certificate.
- `src/web.h`: a small HTTPS server in a thread of its own. The page posts the motion as plain requests, because Safari refuses WebSockets with such a certificate.
- `src/fx.h`: the filter, the echo, the stutter and the theremin.
- `magic-move/ui.js`: the screen with the code.
- `tests/`: the sound measured, the server asked by good and bad clients, the screen drawn.

## Credits

[Mbed TLS](https://github.com/Mbed-TLS/mbedtls) does the encryption, Apache-2.0 (see `magic-move/LICENSE-mbedtls`). How a tool can share Move is from [SHMOVE](https://github.com/ClownBaby420/schwung-shmove) by clownbaby, MIT (see `src/LICENSE-shmove`). The headers in `src/host/` and the drawing of the code are from Schwung, © Charles Vestal, MIT (see `src/host/LICENSE-schwung`).

MIT license.
