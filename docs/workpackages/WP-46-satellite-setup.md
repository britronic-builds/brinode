# WP-46 – Set up more M5Stacks from the tablet

**Repo:** `BriNode` · **Needs:** WP-28, WP-45 · **Hardware:** checklist

## Read

`docs/satellites.md`, `docs/device-api.md` (own messages), `firmware/lib/setup` (the existing page for trains and remote controls).

## Goal

Parents add an M5Stack on the tablet and give its devices a name and a picture. Children only see new tiles
afterwards.

## Scope

1. Own messages in `lib/setup`, specified in `device-api.md` in the same commit: search, pair, rename and remove
   satellites; name, picture and "visible for children" per device; positions of a servo with trying out, as soon
   as there is one (WP-40).
2. Page "More M5Stacks" in the parents' area, next to the one for trains and remote controls, loaded only when opened.
   It lists up to 4 satellites and shows link, signal strength, battery and "update needed".
3. First pairing in at most three steps: bring the new device into the Wi-Fi (at its display, as today), choose
   "satellite" there, connect on the tablet and tap "Yes" at the device.
4. When pairing, hand over name and password of the main device's access point as second network.
5. Pictures for station, house and street lamp in the style of the picture set, below 1 kB each when packed.

## Out of scope

Wi-Fi access of the satellite from the tablet, trains at satellites (WP-47).

## Acceptance

- Host tests for `lib/setup`, Playwright for the page.
- No text for children on the tablet.
- Removing a satellite ends a running program; stored chains are kept.

## Hardware checklist (project owner)

1. Add the second M5Stack using only the way in step 3. Did it work without instructions?
2. Build and start a chain with train and station light.
