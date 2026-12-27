# Soundscapes

Press **A** to open Acoustics. Click the theme name in the top left and
choose from the dropdown. With the keyboard, press **Enter**, use **↑** or
**↓**, then press **Enter** to select or **Esc** to cancel.

- **Acoustic** blends water, wildlife and instruments.
- **Synthesizer** plays a live score of evolving pads, bass and melodic leads.
- **Sakura** weaves traditional Japanese koto, multi-octave shakuhachi and temple-garden accents.

Themes crossfade over four seconds. Each has its own sound list and remembers
a separate mix for every biome.

## Make a mix

- Scroll with the mouse wheel, drag the scrollbar or use **Page Up** and **Page Down**.
- Select **Preview** to hear a sound without changing its switch. This works
  even for sounds set to **Off**. Keep master audio on and the tank running.
- Toggle individual sounds or choose **All On**. An asterisk marks a manual
  choice. **Biome Mix** restores the defaults for just this theme and biome.

The app remembers your last theme, master mute and volume when you restart,
even if you launch with a different `--biome`. Save a tank in **Ecosystem
Studio** (**K**) to keep its custom mixes. Loading a saved tank by hand
recalls its own theme. Switching themes leaves that tank file unchanged
until you save it again.

## What to listen for

Use **B** or **Shift+B** to cycle through biomes. Here are a few sounds from
each default mix.

| Biome | Acoustic | Synthesizer | Sakura |
| --- | --- | --- | --- |
| Luminous Deep | Whale Call and Medusa Gong | Solitude bends a brass melody over slow strings | Twilight koi-pond koto and warm Otsu shakuhachi at 52 BPM |
| Subglacial Vault | Ice Fracture and Glass Armonica | Prism leaves high, beating harmonics under the ice | Crystal koto harmonics, Orin bell and Kan/Daikan bamboo under ice |
| Sulphur Spires | Vent Bubbles and Trautonium | Faultline opens a resonant filter on a low growl | Brooding C Iwato koto, deep Otsu Muraiki and Distant Taiko |
| Kraken's Lair | Cavern Drops and Trumpet Marine | Cathedral shifts between vowels in a long stone echo | Sunken stone-echo In-sen koto, deep Otsu and Sho Mist fifths |
| Sunlit Reef | Reef Crackle and Marimba Ripple | Afterglow skips through a softly filtered arpeggio | Bright 78 BPM Yo koto waves, Kan/Daikan flute and Furin chimes |
| Kelp Forest | Frond Brush and Kelp Floats | Mirage plays a breathy reed with a late vibrato | Swaying Kumoi bamboo grove, Shishi-odoshi and Korokoro flute |
| Whale Fall | Bone Resonance and Abyssal Drone | Elegy draws a low, bowed line through the dark | Solemn 42 BPM deep Otsu elegy, Orin bronze and long silences |
| Mangrove Roots | Canopy Rain and Wind Chimes | Velvet plays electric piano among scattered pulses | Kyoto tea-garden koto conversations, Shishi-odoshi and Suikinkutsu |
| Silver Tide | Glass Armonica and Shakuhachi Whisper | Glint climbs and turns over swelling strings | Agile 74 BPM Sararin sweeps, Chidori koto and upper Kan/Daikan |
| Open Voyage | Contrabass Flute, Handpan Drift and Silk Harmonics | Wayfarer pipes and Compass pulses over open chords | Expansive Haru no Umi sea waves, Sho Mist and drifting breath |

**A conversation in Sakura.** In Luminous Deep, listen for Koto Melody on
one side of the tank. The shakuhachi can answer from the other side, following
the same rise and fall at a slightly more relaxed pace. Sometimes the koto
gets the last word with a pair of soft plucks or harmonics. Bells and water
harp drops wait for a gap, and some longer pauses leave just the garden.

**Inside the Silver Tide.** As the shoal approaches, listen for a soft rush
travelling across the stereo field. In Acoustic, leave Ocean Bed on to hear
the water move beneath the glass bowls. In Synthesizer, the same pass brightens
the strings and lifts Haze. Glint plays a seven-note turn over the changing chords.

**Across the Open Voyage.** Contrabass Flute drifts in from the horizon as an
ethereal harmonic wind-whisper over a faint low pedal, leaving long silences
above a warm submerged current that softly eddies and gurgles as the turtle
sweeps its fins, while Glass Armonica, brushed Handpan Drift, sparse Silk
Harmonics and distant whale calls float past at the pace of the glide. In
Synthesizer, Wayfarer sings
over quartal and Mixolydian sea harmonies while Compass weaves tide-paced
pulses through the stereo tape echoes.

**Under the mangroves.** Start in Mangrove Roots with Acoustic. In the first
half-minute, watch the juveniles dart into the roots as a larger fish passes.
Try switching off Canopy Rain and Canopy Wind to pick out Distant Birds,
Leaf Drops and Wind Chimes. Each breeze swings a simulated clapper among four
to seven tuned bamboo, glass or bronze chimes.

**Slow strings in Luminous Deep.** Choose Synthesizer and add Velvet and Elegy
to the default mix for electric piano and low bowed strings. Listen for Horizon
holding notes across chord changes while Undertow follows the bass. The lead
returns to a short melody over different harmonies.

Left-click open water to feed the fish, or right-click to tap the glass.
In Synthesizer, each feed rolls a soft bell-harp chord drawn from the live
Horizon voicing into the tape echo and shimmer. Try feeding again when the
harmony changes.

When you change biomes, the synth filters and echoes shift over eight seconds.
Compare the low, resonant sound of Sulphur Spires with the clearer, brighter
lead on Sunlit Reef.

## Remote control

Switch themes on a running tank from a second terminal.

```sh
digital-fish-tank ctl sound theme sakura
digital-fish-tank ctl sound theme synthesizer
digital-fish-tank ctl sound theme acoustic
```

Add `--no-persist` for a temporary switch. From a source checkout, use
`./run.sh` in place of `digital-fish-tank`.
See [Switching soundscapes](CLI_AND_API.md#switching-soundscapes) for the JSON API.
