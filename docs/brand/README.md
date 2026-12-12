# CDAL brand

![CDAL](png/readme-header.png)

The CDAL mark is called **0xCD**: a memory cell holding `cd` with a block cursor beside it. C and D are both hex digits, so the mark reads as a byte in memory, and the cursor is the place CDAL fills in for whatever game build is running. The name is set in lowercase monospace, like something you type. Use these files wherever CDAL appears: the README, release pages, mod pages, the Discord server and the docs.

CDAL is an unofficial community project. Don't put these marks next to Crimson Desert or Pearl Abyss logos or artwork, and don't suggest that either endorses CDAL. Where the brand appears, say so in words: "Unofficial community project. Not affiliated with Pearl Abyss."

## Which file to use

The SVG files are the originals. Each PNG is an export of the SVG with the same name.

| You need | Light background | Dark background |
|---|---|---|
| Logo (mark and name side by side) | [logo-horizontal.svg](svg/logo-horizontal.svg) | [logo-horizontal-dark.svg](svg/logo-horizontal-dark.svg) |
| Logo for a narrow space | [logo-stacked.svg](svg/logo-stacked.svg) | [logo-stacked-dark.svg](svg/logo-stacked-dark.svg) |
| Logo with the full name under it | [logo-descriptor.svg](svg/logo-descriptor.svg) | [logo-descriptor-dark.svg](svg/logo-descriptor-dark.svg) |
| The mark alone | [mark.svg](svg/mark.svg) | [mark-dark.svg](svg/mark-dark.svg) |
| The name alone | [wordmark.svg](svg/wordmark.svg) | [wordmark-dark.svg](svg/wordmark-dark.svg) |
| BSX next to CDAL, in the same style | [bsx-lockup.svg](svg/bsx-lockup.svg) | [bsx-lockup-dark.svg](svg/bsx-lockup-dark.svg) |

These ones bring their own background, so they work anywhere:

| You need | File |
|---|---|
| Website favicon | [favicon.svg](svg/favicon.svg), or [favicon.ico](favicon.ico) (16, 32 and 48 px) |
| App, release, Discord server or avatar icon | [app-icon.svg](svg/app-icon.svg), with PNGs at [1024](png/app-icon-1024.png), [512](png/app-icon-512.png), [256](png/app-icon-256.png), [128](png/app-icon-128.png) and [64](png/app-icon-64.png) px |
| GitHub social preview | [social-preview.png](png/social-preview.png) (1280 × 640). Upload it in the repository's Settings, under General, Social preview. |
| README banner | [readme-header.svg](svg/readme-header.svg), or [readme-header.png](png/readme-header.png) (1280 × 320). It's a dark card, so it reads on GitHub's light and dark themes. |
| Nexus Mods cover (CDAL) | [nexus-cover-cdal.svg](svg/nexus-cover-cdal.svg), or [nexus-cover-cdal.png](png/nexus-cover-cdal.png) (1920 × 1080). |
| Nexus Mods cover (BSX & BSX Lua) | [nexus-cover-bsx.svg](svg/nexus-cover-bsx.svg), or [nexus-cover-bsx.png](png/nexus-cover-bsx.png) (1920 × 1080). |
| Nexus Mods header (CDAL) | [nexus-header-cdal.svg](svg/nexus-header-cdal.svg), or [nexus-header-cdal.png](png/nexus-header-cdal.png) (1920 × 480). |
| Nexus Mods header (BSX & BSX Lua) | [nexus-header-bsx.svg](svg/nexus-header-bsx.svg), or [nexus-header-bsx.png](png/nexus-header-bsx.png) (1920 × 480). |
| Nexus Mods cover (Crimson Frame) | [nexus-cover-crimson-frame.svg](svg/nexus-cover-crimson-frame.svg), or [nexus-cover-crimson-frame.png](png/nexus-cover-crimson-frame.png) (1920 × 1080). |
| Nexus Mods header (Crimson Frame) | [nexus-header-crimson-frame.svg](svg/nexus-header-crimson-frame.svg), or [nexus-header-crimson-frame.png](png/nexus-header-crimson-frame.png) (1920 × 480). |
| README banner (Crimson Frame) | [readme-header-crimson-frame.svg](svg/readme-header-crimson-frame.svg), or [readme-header-crimson-frame.png](png/readme-header-crimson-frame.png) (1280 × 320). |
| Icon (Crimson Frame) | [icon-crimson-frame.svg](svg/icon-crimson-frame.svg), or [icon-crimson-frame-512.png](png/icon-crimson-frame-512.png) (512 × 512). |
| A one-colour mark | [mark-mono.svg](svg/mark-mono.svg). The letters and the cursor are cut out of the tile. It takes the CSS `color` of the page, but only when the SVG is inlined; an `<img>` tag shows it black. |

The BSX lockup is a proposal for how BSX could look next to CDAL, not BSX's own logo yet.

## Colour

| Role | Light | Dark | Use |
|---|---|---|---|
| primary | `#D7263D` | `#F04B60` | The cursor in the mark, links, brand emphasis |
| ink | `#0D1015` | `#F1F2F4` | Text, the wordmark |
| muted | `#5F6672` | `#A0A7B2` | Secondary text, the full name under the logo |
| paper | `#FFFFFF` | `#0D1015` | Background |
| surface | `#F3F4F6` | `#171B22` | Panels on the background |
| line | `#E3E5E9` | `#2A2F38` | Borders and rules |

The tile in the mark is ink with white letters on light backgrounds (`mark.svg`), and `#F1F2F4` with `#0D1015` letters on dark ones (`mark-dark.svg`). `#8A919C` ("comment") is only for decoration, like the slash in the BSX lockup and the small line under the README banner; it is too light for text people must read on white.

`accent` in the token files is the same colour as `primary`. [tokens.css](tokens.css) has them all as CSS variables (`--cdal-primary` and so on), switching to the dark values under `data-theme="dark"` or the system's dark mode. [tokens.json](tokens.json) has the same values, the fonts and the contrast ratios for scripts.

Contrast (WCAG 2.2): every colour reaches at least 4.5:1 on paper and on surface, so all of them can be used for text.

| Colour | Light, on paper | Light, on surface | Dark, on paper | Dark, on surface |
|---|---:|---:|---:|---:|
| ink | 19.06:1 | 17.31:1 | 17.01:1 | 15.41:1 |
| muted | 5.78:1 | 5.26:1 | 7.86:1 | 7.12:1 |
| primary | 4.96:1 | 4.51:1 | 5.34:1 | 4.83:1 |

Keep the crimson for the cursor, links and small accents. Don't set long text in it.

## Type

| Use | Typeface | Weight |
|---|---|---|
| The name in the logos (always lowercase `cdal`), headings | [Martian Mono](https://fonts.google.com/specimen/Martian+Mono) | 500, tracking −2% |
| The letters inside the mark | Martian Mono | 700 |
| Body text, descriptions, the full name under the logo | [Hanken Grotesk](https://fonts.google.com/specimen/Hanken+Grotesk) | 400 |
| Code, labels, IDs | Martian Mono | 400 |

Both are free under the SIL Open Font License 1.1. The lettering in every logo file is drawn as outlines, so the files look the same on a computer without these fonts. Write the name as "CDAL" in running text; the lowercase `cdal` is only for the logo.

## Space and size

- The files already include a margin. Outside the file's edge, keep at least 8 units clear around the mark alone and 24 units around a logo, counted in the SVG's own `viewBox` units.
- Smallest sizes: the mark 16 px, the horizontal logo 160 px wide, the stacked logo 100 px wide, the name alone 64 px wide, the logo with the full name 360 px wide. Below these, use the mark alone.
- The app icon is for 64 px and up. From 16 to 48 px, use the favicon: its letters are larger in the tile, so they stay readable.
- The app icon keeps its letters inside the middle of the tile, so a round crop (Discord, GitHub avatars) cuts nothing off.

## Do and don't

1. Do use the files as they are, the light ones on light backgrounds and the `-dark` ones on dark backgrounds.
2. Do keep the proportions and the space around the logo.
3. Don't redraw, stretch, rotate or recolour the mark, and don't add gradients, shadows, outlines or effects to it. Don't swap the cursor for another shape or move it to the other side. To change its colour, use `mark-mono.svg`.
4. Don't colour the mark with anything but the colours above.
5. Don't put the mark next to official Crimson Desert or Pearl Abyss branding.

## Changing the artwork

Edit the SVG, then export the PNG with the same name again at the same pixel size, with any renderer that supports SVG 1.1 (resvg, Inkscape or a browser). The `@2x` PNGs and the stacked logo PNGs are twice the SVG's size; the mark, app icon and favicon PNGs are named after their size in pixels. `favicon.ico` holds the 16, 32 and 48 px favicon PNGs. New lettering, for another project name, is outlined from Martian Mono at weight 500 with −2% tracking, in lowercase, like `cdal` and `bsx` in the BSX lockup.

The Discord server's icon and the bot's avatar are a copy of [app-icon-512.png](png/app-icon-512.png) in the crimson-discord repository (`brand/`). When it changes here, copy it there too.
