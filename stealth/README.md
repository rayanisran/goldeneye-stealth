# GoldenEye Stealth

Finish any level, on any difficulty, without being seen.

1. You start with **1000 points**.
2. Every 1/60 second an enemy sees you costs **1 point**. Several enemies at once cost the same as one.
3. At **0** the mission fails.

The counter's colour:

- **White**: nobody has noticed you.
- **Yellow**: you're out of sight, but a guard is still looking for you.
- **Red**: someone sees you, and you're losing points.

Cameras and drone guns count. Unarmed people and your allies don't.

Your best score and time for each level and difficulty are on the difficulty page. All levels are open from the start.

| Trophy | Points left |
|---|---|
| Platinum | 1000 |
| Gold | 800 |
| Silver | 500 |
| Bronze | any |

## Build on Linux

You need your own GoldenEye 007 US ROM (.z64).

```
bash stealth/linux.sh path/to/your-rom.z64
```

That makes both versions:

- **N64**: `GoldenEye Stealth.z64`, ready for a flash cart. Scores are saved on the cart, like the original game's.
- **PC**: start it with `./build-pc/ge007.x86_64`.

Add `n64` or `pc` at the end to build only one. If something is missing, it tells you what to install.
