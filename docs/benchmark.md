# AltTabPlus first-frame benchmark

Time from the switcher being due to show to its first composed frame (budget: 33 ms p95, 16 ms for Search List, 50 ms for Preview Wall), and from opening (includes the show delay and timer lateness). 7 runs each; the first run of each layout is a warm-up and isn't counted.

| Layout | Theme | Windows | p50 ms | p95 ms | max ms | build ms | from open p50 ms |
|---|---|---|---|---|---|---|---|
| grid | windows-default | 32 | 18.8 | 20.4 | 20.4 | 8.7 | 132.0 |
| grid | light | 32 | 19.6 | 20.9 | 20.9 | 9.7 | 128.9 |
| grid | dark | 32 | 20.4 | 21.8 | 21.8 | 10.4 | 132.0 |
| grid | oled-black | 32 | 19.1 | 20.6 | 20.6 | 9.6 | 122.5 |
| grid | contrast | 32 | 19.8 | 20.3 | 20.3 | 10.0 | 128.7 |
| grid | glass | 32 | 18.4 | 20.7 | 20.7 | 9.5 | 135.1 |
| grid | nord | 32 | 19.4 | 20.9 | 20.9 | 9.8 | 126.7 |
| grid | solarized-light | 32 | 19.0 | 19.7 | 19.7 | 9.5 | 129.5 |
| search-list | windows-default | 32 | 11.7 | 12.9 | 12.9 | 7.2 | 123.0 |
| search-list | light | 32 | 12.7 | 14.5 | 14.5 | 8.2 | 125.3 |
| search-list | dark | 32 | 13.5 | 14.5 | 14.5 | 9.0 | 122.7 |
| search-list | oled-black | 32 | 12.4 | 14.1 | 14.1 | 7.7 | 122.1 |
| search-list | contrast | 32 | 13.4 | 14.7 | 14.7 | 8.3 | 132.6 |
| search-list | glass | 32 | 12.3 | 14.2 | 14.2 | 8.1 | 122.3 |
| search-list | nord | 32 | 14.2 | 15.8 | 15.8 | 7.8 | 132.4 |
| search-list | solarized-light | 32 | 13.6 | 14.6 | 14.6 | 8.4 | 123.7 |
| compact | windows-default | 32 | 8.9 | 11.0 | 11.0 | 7.2 | 120.6 |
| compact | light | 32 | 9.9 | 10.9 | 10.9 | 8.3 | 118.0 |
| compact | dark | 32 | 9.0 | 9.4 | 9.4 | 7.4 | 118.0 |
| compact | oled-black | 32 | 8.8 | 9.4 | 9.4 | 7.0 | 120.4 |
| compact | contrast | 32 | 8.6 | 10.6 | 10.6 | 7.0 | 117.4 |
| compact | glass | 32 | 9.0 | 10.7 | 10.7 | 7.2 | 117.6 |
| compact | nord | 32 | 8.7 | 9.3 | 9.3 | 7.0 | 114.9 |
| compact | solarized-light | 32 | 8.5 | 9.7 | 9.7 | 6.8 | 120.0 |
| filmstrip | windows-default | 32 | 14.6 | 16.2 | 16.2 | 9.0 | 124.9 |
| filmstrip | light | 32 | 14.7 | 15.3 | 15.3 | 8.3 | 123.3 |
| filmstrip | dark | 32 | 14.5 | 15.0 | 15.0 | 8.5 | 128.1 |
| filmstrip | oled-black | 32 | 14.0 | 15.3 | 15.3 | 8.1 | 133.1 |
| filmstrip | contrast | 32 | 14.7 | 15.1 | 15.1 | 8.5 | 118.8 |
| filmstrip | glass | 32 | 14.8 | 15.1 | 15.1 | 8.4 | 125.2 |
| filmstrip | nord | 32 | 14.3 | 15.1 | 15.1 | 8.2 | 130.3 |
| filmstrip | solarized-light | 32 | 14.7 | 15.1 | 15.1 | 9.0 | 125.4 |
| preview-wall | windows-default | 32 | 19.3 | 20.0 | 20.0 | 9.5 | 123.8 |
| preview-wall | light | 32 | 18.3 | 19.0 | 19.0 | 7.9 | 135.7 |
| preview-wall | dark | 32 | 18.7 | 20.4 | 20.4 | 8.8 | 123.2 |
| preview-wall | oled-black | 32 | 18.5 | 20.2 | 20.2 | 7.9 | 126.4 |
| preview-wall | contrast | 32 | 17.8 | 18.9 | 18.9 | 7.4 | 129.1 |
| preview-wall | glass | 32 | 18.6 | 19.8 | 19.8 | 8.9 | 129.2 |
| preview-wall | nord | 32 | 18.9 | 19.0 | 19.0 | 8.3 | 132.6 |
| preview-wall | solarized-light | 32 | 19.0 | 19.2 | 19.2 | 8.2 | 123.1 |
| canvas | windows-default | 32 | 21.1 | 23.6 | 23.6 | 10.8 | 132.8 |
| canvas | light | 32 | 19.5 | 22.5 | 22.5 | 8.7 | 130.6 |
| canvas | dark | 32 | 20.4 | 20.9 | 20.9 | 9.7 | 130.5 |
| canvas | oled-black | 32 | 21.3 | 22.2 | 22.2 | 10.4 | 131.7 |
| canvas | contrast | 32 | 21.3 | 22.4 | 22.4 | 10.9 | 136.2 |
| canvas | glass | 32 | 19.7 | 19.9 | 19.9 | 8.9 | 126.3 |
| canvas | nord | 32 | 19.2 | 21.2 | 21.2 | 8.9 | 131.5 |
| canvas | solarized-light | 32 | 19.5 | 20.3 | 20.3 | 9.6 | 130.9 |
| per-monitor | windows-default | 32 | 18.7 | 19.1 | 19.1 | 9.5 | 136.7 |
| per-monitor | light | 32 | 17.9 | 18.7 | 18.7 | 8.7 | 128.3 |
| per-monitor | dark | 32 | 18.7 | 25.9 | 25.9 | 9.1 | 135.0 |
| per-monitor | oled-black | 32 | 18.7 | 19.4 | 19.4 | 9.3 | 128.9 |
| per-monitor | contrast | 32 | 18.8 | 19.3 | 19.3 | 9.1 | 136.0 |
| per-monitor | glass | 32 | 18.1 | 18.6 | 18.6 | 9.1 | 128.8 |
| per-monitor | nord | 32 | 18.2 | 19.3 | 19.3 | 8.9 | 128.4 |
| per-monitor | solarized-light | 32 | 18.0 | 18.6 | 18.6 | 9.2 | 136.3 |

## With a 4K video background

Every built-in layout with its own `background`: a looping 3840 × 2160 H.264 video (6 MB, `"scrim": "auto"`), under every built-in theme (56 combinations), Release, 3 windows on screen, October 2026. Run with `--benchmark-layouts video-grid,…` on layout files like `{"basedOn": "grid", "background": {"kind": "video", "source": "…/video4k.mp4"}}`.

| Layout | p50 ms (median over themes) | worst p95 ms | build ms (median) |
|---|---|---|---|
| grid | 7.2 | 9.3 | 5.4 |
| search-list | 6.5 | 10.5 | 5.1 |
| compact | 6.5 | 9.4 | 5.4 |
| filmstrip | 7.7 | 11.3 | 5.5 |
| preview-wall | 7.5 | 10.5 | 5.8 |
| canvas | 7.1 | 10.4 | 5.3 |
| per-monitor | 6.8 | 10.2 | 5.2 |

The same as without a background on the same windows (grid and search-list measured alongside: p50 5–10 ms). The first frame shows the video's still; the player starts 150 ms later (creating it costs about 15 ms, which put Search List over its 16 ms budget when it was done while opening). Hiding closes the player on the thread pool (about 350 ms, the decoder is then released). Idle CPU over 10 s, starting 3 s after the last hide: 0.0 ms with the video, the same as without a background (single 15.6 ms timer ticks show up in both now and then). The report ends with this idle measurement.
