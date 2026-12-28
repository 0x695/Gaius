# Changelog

All notable changes to Gaius. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the
version numbers are `x.y.z` (the `VERSION.txt` file). A release is the commit tagged `v<version>`; its notes are the
section below that carries its number (`scripts/release_notes.py`). How a release is made: [`docs/RELEASING.md`](docs/RELEASING.md).

## [Unreleased]

## [0.9.0] - 2026-12-28

The first public beta: Gaius plays a whole career of Caesar, from the start screen to Caesar or dismissal, on Windows, Linux, Android and in a browser. It needs your own copy of the game; none is included.

### The game
- A new career from the start screen (funding, difficulty, the governor's name), then the city: roads, water, housing that grows and merges, services, industry, markets, temples, the Forum, walkers, fire, collapse and the barbarians' raids.
- The province: forts, Cohort orders (patrol, attack, go home), the Imperial Highway, towns, the Great Wall, and battles on the original battle screen with its four tactics.
- The Forum and its advisors (the Treasurer, the Tribune, the Legion, ratings, histories, industry, the governor), the maps screen, the map of the Empire, the yearly notices from Rome, and promotion through the Empire's ranks to Caesar, or dismissal if the tribute is missed.
- Saving and loading in the original's `.SAV` format, eight slots. Gaius writes to its own folder, never over the DOS game's saves.

### Faithful to the original
- The simulation is transcribed from the original executable and checked against real saves: the service and land-value layers match every real save on every cell, a month of steps reproduces six consecutive saves, and the yearly accounts match each save's last year.
- The screens are drawn from the game's own files as the original draws them: the city view, the control bar, the message box, the Forum, the maps screen and the battle screen (several checked pixel for pixel against captures), and the original opening.
- Music and effects play through a transcription of the original's own sound driver on an emulated YM3812.

### Safety nets
- The game saves itself: at each year's end (or every 3 or 5 years, or never: Settings > Game > Autosave) and whenever a promotion is offered, into three rotating autosaves apart from your eight slots.
- F5 quick saves and F9 quick loads (rebindable). The Load page's *Autosaves* button lists the quicksave, the autosaves and the *Away* save, newest first.
- Time stops while the window or browser tab is not in front, and runs again when you return (Settings > Game > Pause when away). If the city has changed since it was last saved, leaving the window or closing the game saves it as the *Away* save, so building done while the clock was stopped is not lost.
- Saves and settings are written whole: a crash or a closed tab part-way through leaves the old file, not a broken one.
- In the browser: the page asks the browser to keep your saves, says so when it will not (Safari clears a site's data after about a week away), reminds you to download a backup, and takes that backup's zip back through *Saves > Add*.

### Robustness
- A damaged file gives a message, not a crash: the file decoders, the simulation, the Forum's pages and the city view are fuzzed under AddressSanitizer and UndefinedBehaviorSanitizer (`docs/ROBUSTNESS.md`), and a handful of problems that only a damaged file could reach were fixed.
- GOG's top folder (the international release beside a `US` folder) plays from the `US` folder; a folder with only the international release, or with files missing, is explained on the setup screen, the Settings screen and the browser page instead of starting a game without pictures.
- File names in any letter case work (`houses.pl8`, `Houses.PL8`), which a case-sensitive file system such as Linux's needs.

### Steam Deck and controllers
- Buttons are drawn as the Steam Deck's own pictures where a binding is shown: Settings > Keys has A B X Y in their colours, L1 R1, L2 R2, View, Menu and the d-pad. A *Playing with a controller* page lists what the buttons do now (whatever they are bound to); it opens once the first time Gaius starts with a controller, and again from Settings > Keys > *Controller help*. A PlayStation or Nintendo controller keeps its own names.

### Saves
- The Load page leads with the newest of the game's own saves (an autosave, the quicksave, the save made when you last left the window), so an autosave is one click from the start screen or the Settings screen, not behind the small *Autosaves* button. The "Autosaved" note stays on screen for four seconds and says where to find it.

### Android
- Import finds Caesar's US folder inside the folder you pick (GOG's top folder works) and copies only that; the picker opens in Download; if the folder holds no complete US release it says so. A GOG top folder copied by hand into Gaius's game folder plays too, on every platform.
- The toolbar is the original's one-row bar on a phone, not a two-row list filling a third of the screen, and a button answers a finger anywhere in its slot.
- A tap on the map shows the building and its cost where you tapped (a finger cannot hover); tapping it builds it. A road, wall, plaza or clearing laid by a finger puts the tool away, so the next drag scrolls instead of laying more.
- Settings can always be left: a Back button on every tab, and Back or a two-finger tap leave them even when they were opened from the start screen.

### Comforts
- A tutorial for the first rank, on for a first career (the start screen's *Tutorial* row and Settings > Game switch it). Each step has a page saying what to build and why, its goal on a line above the control bar and a gold frame on the button to press next; the goals are read off the city and the province, so whatever is already built is passed over. It ends with the promotion, and a last page wishes you luck as the second province begins. In English, German and French.
- The Tribune of the Plebs looks after itself (Settings > Game > Tribune: Automatic, the default). The original leaves it to you: a new game starts with 10 pleb groups on each duty, which covers a city of about 160 buildings, and past that the shortfall is the chance, every month, of a fire, a collapse or worn roads. Left alone, a real 166-house city loses about half its houses in four years. Automatic does what a careful player does with the Tribune's page, once a month: it staffs the fire, building and road duties to what the city needs (from plebs nobody has given work, never from army duty) and sets the welfare so the plebs keep coming. It also keeps the province's road duty staffed ahead of what you lay, so a new road does not wear away in its first month. *By hand* is the original's rule.
- Windows is one `gaius.exe`: the language files are inside it, so nothing else is needed. The release has it alone and in a zip with the readme and the licences.
- Any window size, fullscreen, UI scale 1 to 4, edge, key and drag scrolling, remappable keys and buttons, gamepad play (Steam Deck), touch gestures (Android and phones in the browser), German and French translations of Gaius's own texts (Settings > Language; the game's own messages stay in English, and the game's font has no accents, so the translations are written without them).
- Your choice of Gaius's gold pointer or the original's arrow, and of the original's game pace or a faster one.
- Game files are found without being told (GOG, Steam, the usual folders) or chosen; a browser version imports them from a dropped folder or zip.

### Tools
- Command-line tools for every file format and Python scripts to export the game's pictures, sprites, sounds, tunes and maps, and to list, render, compare and check saves.

### Added in the last weeks
- **Android and Linux are released again**: an APK for phones and tablets (arm64-v8a and x86_64) and a Linux tarball (x86_64, needs SDL 2, the Steam Deck notes inside) in each release, beside Windows and the browser.
- On Android, Back puts the tool away or leaves the page, as the right mouse button does, and opens Settings when there is nothing to leave; it also calls off the name dialog.
- On Android the screen stays on only while time runs, the picture stays clear of a notch or punch hole, both landscape ways work, and the game draws at half the rate while nobody is touching it.
- The Android debug APK's native code is optimised.
- Touch screens (Android, the web on a phone): buttons beside the picture for back / put away, pause, game speed, settings, help and undo; a held finger shows a button's help or names what is on the map; a tap on a message goes to its place; finger-sized allowances on pages, menus and the original's buttons; a pinch ends on a whole zoom. `gaius_viewer --touch` tries it on a desktop.
- With Workshop in hand, the label by the pointer says how many workshops of those goods the city already has ("Workshop - Wheat (1 made)"), before another is built.
- The first tents to fold on poor land bring the remedy once: a tutorial page, or without the tutorial a line ("Poor land - add work, Forum or Baths").
- A cell that a road, pipe, wall or plaza drag could not use is framed in red for a while, on the city and the province map, so the gap it leaves can be found.
- The month's line of losses counts only the cause it names, with the others apart ("5 tents folded, 2 more (click)"), and a lost Forum is named first ("A Forum was lost (click)").
- With a building in hand on the city map, a red frame marks each cell of its footprint that is in the way (water, rubble, a road or a building, the edge of the map). The original has no such mark.
- With Workshop or Forum in hand on the city map, the goods or Forum type chosen is named under the cost ("Workshop - Wheat"), and building a second Workshop of the same goods says so: each of them then earns less.
- **Barbarians in the city.** When barbarians or rioters pull down a building, a line says so once a raid, with a click to the place; without a Barracks it says to build one. The tutorial has a page for the first army sighted (a Barracks, the Cohort, clearing the rubble), and at its last step a line says when rubble or a smaller city is holding the ratings back.
- The tutorial's road page asks for 12 cells, as its goal does (it said twenty).
- **What the month took away.** At each month's end a line says how many houses and buildings went and why -- tents folded on poor land, houses fallen to unrest, buildings fallen for want of upkeep, fires -- and a click goes to the place. The original shows a fire or a collapse one time in five and a folded tent never.
- **A rating the city's size holds back.** Prosperity can rise only 2 for each 400 people and Culture 2 for each 200; once a year, when one of them stands at that limit below what Rome asks, a line says how many people it needs ("Prosperity needs more people - 2000").
- Gaius says why a building or a road was refused: rubble to clear first, water or something in the way, the edge of the map, not enough money (and when Rome sends its one-time 500 Dn). The original says nothing.
- The province map says when the Imperial Highway or a town is linked, and when barbarians cut a road, cut a town off or loot one, or a road wears away; a click on the line goes there.
- With the Highway or a road in hand, the province map frames the junction, the towns still to link and your city, which is named. Leading the Highway onto a town says that it is a town, not your city.
- A warning when the people's tax and the conscription together make unrest grow in every house (for instance a 7 percent tax with the usual conscription, or 20 percent conscription), said again each year while it lasts.
- The ending page has New game. A Caesar who continues governs on with the clock running; a dismissed governor no longer goes back to the city.
- The new year's plaque ("3 BC") at the top right of the city, as the original shows it when a year turns.
- Autosaves of the original game while you record a session: `scripts/record_session.py` reads its state out of DOSBox once a minute and keeps each as a save (`scripts/dosbox_memory.py`, Windows).
- `sim_check SAVE --water MONTHS` shows which fountains of a save run and which alternate.
- The original's online help: press H on the city or the province map for what the command in hand does. Housing, Forum and Temple show their grades.
- A province now opens as in the original: the map of the Empire, then a welcome with your name, rank and province. A key or a click moves on.
- The original's keys on the city and province maps: F1 the map of the Empire, F2 the province, F3 the city, F the Forum, G the maps, R the ratings, S the Tribune of the Plebs, 1 / 2 / 3 the control bar's pages, T pause (Space still pauses too).
- Housing is painted: hold the button and drag, and a plot goes down on every cell the pointer passes.
- Saves can be named: choosing a slot to save to asks for a name, shown on the Save and Load pages.
- The tutorial names the best goods for the province on its Workshop page, and warns once each when the people's tax goes above 6 percent, the industry tax above 5, three years in a row close at a loss, or the Workshops produce nothing.
- Android: Find on phone looks through the phone and its SD card for Caesar's files, as a folder or a zip, and Import takes a zip too.
- Android: Settings > Files > Export saves zips your saves and lets you choose where to put them.
- A cheat in Settings > Game: 1000 Dn into the city's funds, as often as you like, up to the treasury's 25000.
- The Tower: on the city's page 1 it turns a piece of wall into a tower for 10 Dn; drag along a wall to raise one on each piece.
- The original's start screen, in the original's art (funding, skill level, name, load, OK), with Tutorial and Settings above it. Keys: up and down for the funding, left and right for the skill level, Enter for OK, N for the name, L to load, T for the tutorial.
- The name dialog has an OK button, for a mouse or a finger.
- On the province map, the original's pointer shows which stage a Cohort's order is at (pick a Cohort, then its target).
- The playtest bot pipes water from a reservoir on the nearest lake to each fountain, and its career reaches Caesar again with its default settings.
- The province map has the original's minimap at the top left, and its title plaque names the command under the pointer.
- The city and the province open where the save left them.
- The original's opening ends with the Golden Sector logo, as it does in the original, and its pictures and credits take the original's times (measured in the GOG release's DOSBox: 2.4 s a picture, about 51 s of credits).

### Changed in the last weeks
- The tutorial's reserve line prices the Imperial Highway and the towns' roads by their cheapest ways across the province's ground (a cell costs double or four times on rough ground), with a quarter more; it had shown about half of what players paid. Its Housing page now says that the land is poor beyond two cells of the Forum.
- Android and the Steam Deck: a screen with 3 or more pixels to a picture pixel (a 720p phone, the Deck) gets the original's one-row control bar; the double-size bar covered half the picture.
- Settings, the save and load page and the name dialog stop the game's clock while they are open, as the original's Options screen does.
- Tribune: Automatic also lets plebs go and lowers a duty when the city has shrunk, so their welfare no longer empties a smaller city's treasury.
- The start screen's funding arrows: up is more money.
- The tutorial asks for the Imperial Highway while there is money for it (after 500 people, not 2000), shows what the steps ahead still cost on a line above the goal, and warns once when the treasury falls below that. Its pages now say that a second Workshop of the same goods earns less, and to pipe each Fountain to a reservoir.
- A recorded session's film has the two games' own sound only.
- With the tutorial on, the first promotion is offered as soon as the ratings' average reaches 35, even if one rating is still under 12. Without the tutorial, and from the second rank on, Rome asks what the original asks.
- The name dialog: the first key typed replaces the old name, spaces are allowed, and the name is centred. A line says how to finish.
- W, A, S and D no longer scroll the map (S is the original's key for the Tribune); the arrow keys, the mouse at the edge and a middle-drag do.

### Fixed in the last weeks
- On the province map, a building command in hand shows the dashed frame and the price of the cell under the pointer, doubled or quadrupled by rough ground, as the original does.
- A line about a cut road is said once for each army, not once for every piece of road it tramples; a click goes to the latest damage.
- The frame on the province bar goes when the command is put away, and clicking news from the province keeps the command in hand.
- The building preview and the red marks end where the map does, not over the control bar, and the mark along the edge of the map is thicker.
- A line at the foot of the screen ("Autosaved") waits while a full-screen page is up (the yearly news, the Forum, a battle, a promotion) instead of covering it.
- The tutorial's goals and goal line count the people as the Treasurer does (the count the game makes once a month), not the houses as they stand that moment; the two could differ by hundreds where houses rise and fall every other month.
- The new year's plaque shows on the province map too, as in the original: the province's minimap was already leaving room for it, for no visible reason.
- F2 and F3 leave the Forum, the maps and the map of the Empire for the province or the city, as in the original.
- Taking up the Highway brings its junction into view if it was off the screen, under the province's minimap or behind the tutorial's lines; where the map cannot scroll that far, the minimap steps aside while the Highway is in hand.
- A click on the city's or the province's minimap takes the view there; with a building or a road in hand it built under the minimap.
- Saves written by Gaius keep where the city and province views were, so a quickload or a loaded slot no longer opens at the map's top-left corner.
- The province's news lines and the unrest warning stay until the game has run on for a while, so they are not gone while the clock is stopped or while you read; a refusal no longer replaces news, and the unrest warning and the autosave line no longer cover a page's title.
- Painting houses over existing plots, or dragging a road over your own pieces, no longer reports a refusal; a road at a corner of the Imperial Highway says to cross it on a straight piece. "Your city" stays labelled at the screen's edge.
- Going to a message's place (or a province alert's) right after loading a save now moves the view there; the save's own scroll was put back over it the first time the map opened.
- On the province map, the spots where armies appear are drawn as the original draws them (water or grass), not as black squares.
- The city's minimap follows the original's rule for water and its colours, and both minimaps hide while a message or the new year's banner shows.
- A barbarian army on the province map read walls, gates and the Imperial Highway wrongly: a road made it announce the highway, highways could never be wrecked and gates were wrecked like roads. It now follows the original.
- Messages answer the buttons as in the original: a left click dismisses one, a right click goes to its place.
- The name toast no longer stays on screen after the dialog closes, and toasts no longer cover a page's buttons.
- The browser's saves backup keeps the names of the save slots.
- Dragging a finger across the map scrolls it with the finger; it moved three to five times as far (a middle-mouse drag on the desktop too).
- Housing is painted by a one-finger drag on a touch screen, as with a held mouse button.
- A save's name is confirmed with a two-finger tap or gamepad B (Escape or Back calls the save off), and on a touch screen the name being typed shows at the top, above the keyboard.
- A building previewed by touch is centred on the finger, and one that cannot be built there says so.
- German Settings > Keys fits its buttons on the screen; the tutorial's best goods line no longer runs into its label in German and French; the Forum's caption is translated.
- Android's game search and import: a damaged zip is skipped instead of ending the search, the game already there is kept until the new copy is whole, a refused permission is reported (and no longer starts a search later by itself), and the search works on Android 10.
- The Forum's picture has a Back button: on a phone the strip of tabs at the top could not be reached, and a finger has the right button only as a two-finger tap.
- The treasury holds at most 25000 Dn, as in the original. Without the limit a very rich city's funds could wrap round and be lost at the year's end.
- A click on a Cohort's or an army's picture on the province map now takes it: only the lower edge of the picture had counted, so Patrol and Attack kept asking for a Cohort.
- The Fort command says so when the province already has its ten Cohorts, instead of doing nothing.
- `scripts/record_session.py --video` films the Gaius it was told to start (`--gaius-exe`), whatever the program is called; a release build had given a black film.
- A Barracks built by the player now sends its patrols: it was placed without the record the patrols start from. Barracks in older saves are mended when the save is loaded.

### Known limitations
- The US release of Caesar is the one supported; the international release (a different executable) is not, and Gaius says so when it is given that folder.
- Not yet tried on a Steam Deck or a physical Android phone (Android on the emulator only). The browser version has been tried in Chromium and Firefox, not Safari.
- The Android APK is debug-signed unless the release had the signing secrets, and the Windows exe is not signed: Play Protect and SmartScreen may warn.
- The Cohort 2 hand-over (the optional external battle program) has not been tried with the real program.
