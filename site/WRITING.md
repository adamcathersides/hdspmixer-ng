# Writing for this site

**Reader:** an audio engineer or producer on Linux. Knows signal flow, buses, talkback and
dim. Does not program, and may never have used a terminal.

## Tone

- Factual and brief, like the manual of a studio device. Not conversational: no jokes, no
  greetings, no "let's", "simply", "just", "you'll love", no exclamation marks.
- Instructions are commands: "Click **Main**." One action per step.
- Present tense. Sentence case in headings.
- Studio terms, used the same way everywhere: channel, fader, send, output, mix, monitors,
  headphones. "Playback" is what software plays; "input" is what comes in at the card.
- Names of controls exactly as in the window, in **bold**. Keys in `<kbd>`.
- No words from inside the program: gain matrix, socket, daemon, layout, adopt. The pages in
  Reference may name the service.
- British spelling.

## A page

1. `title` and a `description` of at most 15 words that says what the reader can do.
2. A picture or clip near the top, if the page is about something to see.
3. `<Steps>` for anything done in order, at most 7 steps.
4. Then details, in short sections. A paragraph has at most 3 sentences.
5. One subject. Over about 350 words, or 5 headings, is two pages. Link, do not repeat.

A `:::caution` is only for what can get loud, or lose work. One per page at most, if possible, before the step
that it is about. `:::note` and `:::tip` rarely.

What has not been tried on a real card is said so, on the page about it.

## Pictures and clips

- `npm run pictures -- ../build/screenshot` takes the pictures in `scripts/pictures.list.mjs`
  again; `npm run films -- ../build/screenshot` makes the clips in `scripts/films/`. Both use
  a simulated card. Do this after a change of the window.
- Numbers in a picture are explained by a numbered list right below it.
- The alt text says what to see, not "screenshot of".

## Links

Between pages with the full path: `/hdspmixer-ng/mixing/matrix/`. The build fails for a
broken one.
