# Personal startup menu theme

A personal, standalone visual-design prototype; no firmware, bootloader, OS, or device settings are modified.

## Preview

Open `preview.html` in a normal browser. The left-side menu has simulated choices, selected states and a countdown. Choose either of the two personal wallpaper designs, a starfield, plain black, or import your own local PNG/JPEG/WebP (20 MB max). The last choice and imported image can be retained in browser-local storage when supported. Restore defaults to the full-body asset without discarding the last custom image. Invalid imports leave the previous theme unchanged. No uploads or system actions are performed.

The two selected character wallpaper assets are in the user's privately delivered theme package rather than this public fork. Place the two files in `assets/mai-full.jpg` and `assets/mai-portrait.jpg`; the preview also works without them using a fallback background. Wallpaper is separate from the interactive menu; avoid baking the OS options into the background.

## Acceptance

20 mocked DOM state checks passed (theme selection, file validation, fallback, local persistence, OS selection and countdown). Actual browser and physical tablet boot-screen acceptance remain unverified. No upstream PR.
