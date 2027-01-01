# Changelog

All notable changes to OpenTricky. Versions follow [Semantic Versioning](https://semver.org/); `-unstable` marked the test releases before 0.1.4, the first stable one.

## [0.2.1] — 2027-01-02

**This version is needed to play online: 0.2.0 can no longer join.** Two places threw you down for no reason, in Mesablanca and in Merqury City Meltdown. They no longer do. Online, a race no longer waits a minute for a player who is gone, and watching one is clearer. What your room says comes to you on a card, in the game too. The first *SSX* is closer to the original game, from the gates to the finish. And a controller now reaches every button of the launcher.

### New
- **Your room, on a card**: a player joins, leaves, gets ready or writes, and a card slides in at the bottom right. It shows their rider's face. You see it in *FREE RIDE*, and on the other pages of the launcher, the *WORKSHOP* included. In a race, you see who joins, who leaves and what is written, for three seconds. There is no sound.
- **RACE IN 8**: in *FREE RIDE*, the last seconds before your race now count down at the top of the screen. They use the letters of your race display.
- **FREE RIDE while the others race**: you came late, you are out, or your own race is over? Press *RIDE* and ride alone. It works during the podium too, and from a place to watch. Your results and your next race call you back.
- **A full room says WATCH**: one click takes you in to watch, from the rooms and from your friends. *JOIN WHEN FREE* is there for the next free place. Before, *FULL* was greyed out.
- **Before a race of the first SSX**: your rider talks to the crowd, warms up, or sits in the snow, depending on the event. The cameras are the ones of its disc. Riders who lead with the right foot are mirrored, as in that game. All of it is closer to the original game.
- **Write while the others race**: the chat stays open for everyone who isn't racing. Those who race see your message on a card, and can write once they have finished. It closes only while a race loads.

### Fixed
- **Mesablanca, the railway you can grind**: you could be thrown off with nothing in your way. Two of its wooden sleepers were solid, and reached a little above the rail. This came from the original game. They no longer touch you, offline and online.
- **Merqury City Meltdown, the gate after the fans**: if you came fast, you hit it before it had time to open. That came from the original game too. Once it starts to open, it lets you through. The same gate of Merqury City, in the first *SSX*, is fixed as well.
- **Online, resets in a race**: everyone started again at 30 km/h, and at the foot of a climb it could cost many seconds. You now get back the speed you had. After a fall, you ride again a second and a half after it began, however fast you press. The rule is the same for the CPU riders.
- **Online, the CPU riders**: all of them kept pace with one player, the one whose PC runs the race. They are now shared between the players who are racing, in the order of the race.
- **Online, the wait at the start**: a player whose game had closed could hold everyone up for more than a minute. The race now starts without them, usually in about ten seconds. If their launcher or their PC is gone, it takes about twenty. Someone who is only slow to load keeps their place, and the screen says who is loading.
- **Online, after you finish**: the line said you were waiting for someone who was already there, and its seconds could go back up. It now names only the riders on their way, and the seconds only go down. The buttons beside it no longer move.
- **Online, the buttons of that view**: the seconds show for the last thirty only. *Camera* says for a moment which view you chose, and *Switch rider* is dimmed when there is nobody else to watch.
- **Watching a race, the trackside camera**: it could stay behind while its rider was far away. If it loses sight of the rider for a second, it goes back to following them, until the next place on the track.
- **Watching a race, the camera button**: two presses could show the same picture. Each press now shows another one.
- **Watching a race, Uber tricks**: *UBER TRICK* is back on the screen while the rider does one, without the buttons.
- **Online, Tokyo Megaplex of the first SSX**: the camera at the foot of the wind tunnel never came on. It is now the same as offline.
- **Online, whose PC runs the race**: a player whose connection stalls in a race no longer runs the next two. This needs at least three players to tell.
- **FREE RIDE, when everyone else is ready**: you are called back at once, in ten seconds. The others no longer wait for the whole countdown.
- **The chat**: if a message got no answer from the room, nothing you wrote after it was sent, and nothing told you. After five seconds, your words now come back in the field.
- **Small things in a room**: the pencil of *LOOK* opens the *WORKSHOP* again when your rider has looks. On the podium and in the results, a message comes with its rider, not before. A long rider and board name no longer touches the edge of its card.
- **The race display of the first SSX**: online, or in a race started from *PLAY*, two medals showed at the finish, one over the other. There is one now, and the countdown at the start has its golden numbers again.
- **The first SSX, resets**: after a fall, you could start again in the wrong place. Before the pit of Tokyo Megaplex, you could even face the wrong way. You now start again as in that game: on the path you were following, at the place you had reached.
- **The first SSX, what breaks**: the windows of Merqury City vanished when you went through them. They now burst into pieces. The pipes under the long rails of Mesablanca jump when you knock them off, as in that game.
- **The first SSX, its riders' voices**: Hiro answered with Brodi's voice when you chose him. Each of the eight now says their own line from that game. In a race, the line fits the moment: after a big trick, Mac no longer says what he says after a fall.
- **The first SSX, Jurgen in the menus**: his head floated a little above his collar. It no longer does.
- **The first SSX, the announcer**: he no longer calls Hiro Brodi, or Jurgen Luther.
- **The first SSX, the scene at the finish**: it stopped just before your rider spoke. It now plays to the end.
- **The first SSX, your rank**: the screen said one rank and the announcer another. Both now use the ranks of that game: a first gold medal makes you *Sensei*. With Hiro or Jurgen, the film of Brodi or Luther no longer plays.
- **The launcher with a controller**: some buttons couldn't be reached, and a direction could jump over half the page. Every button can now be reached, and the way back is the way you came. *B* closes what is open before it leaves a page. The D-pad scrolls while you hold it, as the stick does.
- **A controller in a room**: *Down* goes from your rider to your look, *FREE RIDE* and *READY*. *A* on your own card opens your look. *READY* shows the button that presses it. In a room with a chat, *LB* no longer changes your rider by surprise.
- **The launcher's memory**: each new look seen in an evening stayed in memory until you closed it. It now keeps a limited number of them.
- **Screenshots**: a picture taken with *F12*, or a burst with *Shift+F12*, was lost if you closed the game right after. They are now saved first.
- **Adding the first SSX**: a damaged song on the disc image went unnoticed. The launcher now tells you that the image is damaged.

### Changed
- **Motion blur** is now *Off* or *On*. *On* is the former *Subtle*. If you had chosen *Strong*, it is now *On*.
- **If you have added the first SSX**: the launcher prepares a part of it again after the update, usually in less than a minute. Keep its disc image where it was, because the launcher reads it again.
- **The leaderboards** stay as they are, and every run on them keeps its place.

## [0.2.0] — 2026-12-30

**This version is needed to play online**: 0.1.13 can no longer join. The first *SSX* is now in the game, with your own PlayStation 2 disc of it, and six of its tracks can be raced online. It brings its nine tracks, its menus, its music and its World Circuit. Its eight riders come too: in *SSX Tricky*, they are in *OUTFIT*, Hiro as an outfit of Brodi and Jurgen as one of Luther. Online, your room has a written chat, and you can ride alone while it fills up. The looks you make in the *WORKSHOP* are now in the game's own *OUTFIT* screen.

### New
- **The first SSX**: on the launcher's home page, press *Add disc* and choose your own disc image of the first *SSX*. It must be the PlayStation 2 version, USA release: an `.iso`, or a `.cue` with its `.bin`. The launcher then prepares everything by itself, usually in a minute or two, and keeps about 431 MB of files. You can play *SSX Tricky* meanwhile.
- **R1 at the title screen** goes from *SSX Tricky* to the first *SSX*, and back. The menus, the voices, the music, the race display and the panels of a race change with it. You ride as in *SSX Tricky*, with the same tricks and the same scoring. The rider's page, the trick book, the loading cards and the split-screen pages have its look too.
- **Its nine tracks**: Snowdream, Elysium Alps, Mesablanca, Merqury City, Tokyo Megaplex, Aloha Ice Jam, Pipedream, Untracked and Warm Up. Each has its own light, snow, crowd and sounds, as on the disc.
- **The first SSX online**: in a single race, Snowdream, Elysium Alps, Mesablanca, Merqury City, Tokyo Megaplex and Aloha Ice Jam. They join the track vote when every rider in the room has the disc. The host can also pick one: the room is then for those who have it. These races count in your history, not for ranks, medals or records.
- **Warm Up**, in *Freeride*: Mac welcomes you on the screen, then gives his twelve lessons. A controller shows the buttons of each one, in your own button style. He says goodbye at the finish.
- **Around the race**: on these tracks, you get a piece of advice before the start. Each place has its music and its loudspeakers. The credits of the first *SSX* are there too.
- **Its World Circuit**: the events open in the first game's order, with its medals and its ranks. This career starts from zero and has its own save. Your *SSX Tricky* save isn't touched.
- **Its riders**: Mac, Kaori, Elise, JP, Zoe and Moby can look as they did in the first *SSX*. In the first *SSX*, Hiro and Jurgen are there from the start, in the place of Brodi and Luther, who stay in *OUTFIT*. In *SSX Tricky*, you find them all in *OUTFIT*. Pick Brodi for Hiro (*Hiro 1* to *Hiro 4*) and Luther for Jurgen (*Jurgen 1* to *Jurgen 4*). For the six others, look for *Classic 1* to *Classic 4*. Each has their own boards and their own voice in races. They ride in both games, with the stats of the *SSX Tricky* rider. Online, you see yourself as one of them, and the other players see the *SSX Tricky* rider.
- **A chat in your room**: press `T`, *RB* on a controller, or *CHAT*. Messages are short, up to 60 letters, and the chat closes during a race. Guests have eight ready-made phrases. So do players with a controller, who can also write. You can *MUTE* a player or *REPORT* a message, and the host can turn the chat off.
- **Write with a controller**: press *A* on a field, and a keyboard opens at the foot of the page. It works for every field: names, room codes, friends, looks, and the chat.
- **FREE RIDE while you wait**: from your room, ride alone on Untracked or Pipedream, with no clock and no score. A line in the game tells you who joins. When the race is about to start, you are called back in time for the track vote.
- **Twelve looks for each rider**: *LOOKS*, in the *WORKSHOP*, keeps up to twelve, and one click wears one. In the game, each look has its own line in *OUTFIT*, under the name you gave it, offline too. A look that only changes the board has none. *CUSTOM* keeps up to twelve of your own designs for each part, instead of four.
- **The WORKSHOP has its own icon**, on the left of the launcher. It opens without an account.
- **PLAY when nobody is there**: it offers the challenge of the week. Once you have a run on the leaderboards, it also offers a ghost within your reach.
- **MODS**, a new page of the launcher: choose your race display, the one of *SSX Tricky* or the one of the first *SSX*. It is used in all your races, online too. In split screen, the display is always the one of *SSX Tricky*.
- **New skyboxes**, in *MODS*, *SKYBOXES*: new, sharper skies for Garibaldi and Snowdream. *USE* prepares it the first time, which takes a few seconds. Only you see it. The other tracks will follow.
- **Your own skyboxes**: *ADD A FILE*, on *INSTALLED*, takes a skybox made by a player.
- **Motion blur** and **Vignette**, in *GRAPHICS*. *Recommended* has them (*Subtle* and *On*); *Original Xbox* and *Steam Deck* do not. The riders and the race display stay sharp. There is no motion blur in split screen.
- **Music in the online pages**: the songs of *SSX Tricky*, read from your own disc, and those of the first *SSX* if you added it. *SOUND*, in the account menu, changes the song and the volume, or turns it off.
- **Two buttons for the camera**: *Change camera* and *Look behind*, in *CONTROLS*. Neither has a button until you choose one. The view you leave is the one of your next race.
- **Near camera**, in *CONTROLS*: *Farther* moves the near view back by a quarter. *Original* stays the default.
- **Distant haze**, in *GRAPHICS*: the far distance fades softly into the sky, instead of being cut off. It is on in *Recommended*, and off in *Original Xbox* and *Steam Deck*.
- **Who joined, who left**: when you are on another page of the launcher, a line tells you for three seconds. It also tells you once when everyone is waiting for you.

### Fixed
- **Online, the start of a race**: a game that was late could start after the others. All the games now start together at GO. The countdown can last a moment longer.
- **Online, the Pro buttons**: a race always used the default buttons, whatever you had chosen. Yours are now kept, with your vibration and brightness settings. *Button layout*, in *CONTROLS*, sets *Default* or *Pro* for solo and online.
- **Showoff snowflakes**: about fifty of them, over all the tracks, didn't respond when you came from one side. They now count from both sides. The runs already on the leaderboards keep their places.
- **Online, falls**: another rider could fall in the air a moment too early on your screen. They now fall when their player does.
- **Online, what moves on a track**: some things were not in the same place in every game. For example, the revolving door of Tokyo Megaplex, or the balloons of Snowdream. Both are now in the same place for everyone. What a rider hits, a barrier or a flipper, now moves at the same moment for everyone.
- **Online, a race nobody finishes**: the game stayed open over the results. It now closes by itself.
- **Split screen**: at 74 mph, the number moved away from *mph*. They now stay together.
- **Split screen on a wide display**: black bars could come and go while one player crossed the finish of Tokyo Megaplex. The picture now stays wide until both have finished.
- **Split screen, the same rider in both halves**: this could happen when both controllers pressed a button at the same instant, while choosing riders. It no longer does.
- **Outfits and boards in the game's menus**: only the first rider shown kept the ones you had chosen. All twelve now do.
- **The finish of a race**: for an instant, the riders could stand waist-deep in the snow. They now stand from the first picture.
- **Wide screens**: black bars flashed for one picture when the table of times opened after a race. They no longer do.
- **Snowdream**: a thin blue edge could show around the openings of its railings. It is gone.
- **Starting the game**: very rarely, it stopped at once with an error message. It no longer does.
- **HD HUD**: it didn't show when OpenTricky was in a folder with some letters, Cyrillic ones for example. Now it does.
- **Things that turn**: the fans of Merqury City Meltdown, and other things that keep turning, stopped for an instant at each turn. They now turn smoothly.
- **Small graphics cards**: on a first start, a PC with only a small graphics card now gets the lighter *Steam Deck* preset.
- **The bug report**: its zip now takes the last three crash reports, and the names of your folders are better hidden in them.

### Changed
- **The HD textures option** is gone from *GRAPHICS*. If you had set a pack, it stays in use, and you can change it in *MODS*, *TEXTURES*. Its compressed pictures now take less video memory.
- **Loading screens**: offline, the loading screen of a race stays about seven seconds, so that you can read it. *A* or *START* skips it once the track is ready.
- **UPDATE**: from the next update on, one press installs it, from any page of the launcher.
- **The host's button** is *READY* first, then *START*.
- **Choosing your rider**: *RACE GHOST*, *PLAY SOLO* and *RIDE AGAIN* now ask who rides, and in which look, once you have pressed them. It works the same way on every page.
- **PROFILE** no longer counts your riders as if some were locked: all twelve are yours from the start. *TRACKS* is easier to read there, and so are the results of a Showoff. *WITHIN REACH* is now only in *RECORDS*, *RIVALS*.
- **Button pictures** show in the online pages only while you use a controller. With a mouse, there are arrows to click.
- **The source code**: the repository keeps the offline game and the launcher of 0.1.13. What is new in 0.2.0 is not in it, except in the files adapted from xemu.

## [0.1.13] — 2026-12-26

In a Showoff online, Pipedream now takes six riders, instead of four. From Monday 28 December, everyone rides the challenge of the week with the same rider. After an online race, the black screen before the results lasts a few seconds, instead of ten or more, and a player knocked out of a World Circuit can watch the next heat in a room of two or three. *PROFILE* counts the events of each rider, by mode. **This version is needed to play online**: 0.1.12 can no longer join.

### Fixed
- **Online, the black screen at the end of a race**: once the race was over, the games of the room waited 8 more seconds before they closed. They now close as soon as every player has the final ranking. In our tests, it usually lasts 2 to 5 seconds, instead of 10 to 14.
- **Online, watching the next heat**: in a World Circuit where a single rider went through, as in a room of two or three, the players knocked out were refused when they wanted to watch the next heat. They now get in when their game opens within 8 seconds of the start, and see the heat from its start to the finish line.
- **Online, a connection cut just after the finish line**: the launcher said *Didn't finish*, although the finish counted. It no longer does.
- **PROFILE**: the events of all your riders were counted together, and shown under each of them. Each rider now has its own, in four tabs: *RACE*, which is new, *CIRCUIT*, *SHOWOFF* and *TIME*. A place taken by a team says *TEAM*, and the medals are called *SHOWOFF MEDALS* there too.
- **RIVALS, with a mouse**: only the first cards could be reached. Two arrows and the mouse wheel now go through all of them.
- **A room that can't be created**: the page could stay black. It now comes back, and says what happened.
- **Launcher settings**: a setting changed without pressing *SAVE* was lost when you closed the launcher. It is now kept.
- **The launcher with a controller**: the selection could leave the *SOUND* window for the page behind it, jump over the list of rooms, or be lost when its button went away.
- **Linux and Steam Deck, the bug report**: its zip went to a folder hidden among Proton's files. It now goes to your own desktop, and the launcher shows where.

### New
- **Pipedream with six riders**: online, a Showoff on this track stopped at four, the places of its two start gates. With five or six riders, a third gate now stands beside them, and everyone has a place. Teams can ride there with six too, two teams or three.
- **The challenge of the week has a rider**: from Monday 28 December, *THIS WEEK* names one, a new one every Monday, and *PLAY* starts with them, in the outfit you gave them. Some weeks ask for a type of board too. A run with another rider goes on the track's own leaderboard, as before, and the results say which rider the week asks for.
- **A menu for each rider of your room**: click a card, or press *A* on it. *PROFILE* opens over the room, *ADD FRIEND* and *SWAP TEAM* are there too, and *REMOVE* for the host.
- **INVITE**, in *SOCIAL*: one press on a friend who is online opens a room and invites them.
- **CREATE A ROOM** opens with the settings of your last room. *DEFAULTS* puts the usual ones back.
- **TRACKS**, in *RECORDS*: past the first ten, the board also shows the rider just ahead of you and the one just behind. *NEXT* opens the line of the rider to beat, to watch their run or race its ghost.
- **A solo run you leave before the finish** shows *NOT FINISHED*, with your best, your place and the next rider to beat.
- **The launcher's button in the taskbar lights up** when the countdown starts, when the track vote opens or when a friend invites you while you are in another window. No window comes to the front.

### Changed
- **The account menu**, under your name: your portrait, a sign for each line, a switch for Discord and the colour of your ghost. With *Appear offline*, your dot is grey.
- **SOCIAL**: a friend who is offline keeps the portrait of the last rider you saw them with, in grey.
- **The buttons that leave, close or remove something** are dark, with a red word.
- **The track vote**: once it is over, its title is the name of the track that won.
- **The launcher** no longer draws a page again when nothing on it has changed.

## [0.1.12] — 2026-12-24

If the relay between players fails during a race, the game finds another way and the race goes on: a player who can't be reached has 15 seconds to come back, instead of 5. After changing rooms, you no longer end up riding alone. In a Showoff in teams, the place on screen is your team's. At Tokyo Megaplex, the camera always follows your rider. **This version is needed to play online**: 0.1.11 can no longer join.

### Fixed
- **Online, a relay that fails during a race**: the games of a room talk to each other through a relay. When it stopped answering, your game had 5 seconds to find its way back, then you were out of the race. If the relay between players fails during a race, the game now finds another way and the race goes on. A player who can't be reached has 15 seconds to come back, and their race counts.
- **Online, a game that stops just before the finish line**: its rider could cross the line alone and be ranked, with a time nobody rode. It no longer is.
- **Online, after changing rooms**: when riders had dropped out of a race in the room you left, a race in the next room could start without some of its players, even the host, and you rode alone.
- **Online, Tokyo Megaplex**: the camera always follows your rider.

### Changed
- **Showoff in teams**: the place at the top left is your team's, among the teams, instead of your own among all the riders. When you watch, it is the place of the team of the rider you follow.
- **Standings**, while you watch a race (hold *Square*, or *X*): redrawn, with each rider's time, gap or score. With teams, each team has its total, with its riders under it.

## [0.1.11] — 2026-12-24

A lap of Tokyo Megaplex you had ridden online could go uncounted: this is fixed. In a Showoff in teams, your score is in your team's colour, and *RECORDS* is simpler. **This version is needed to play online**: 0.1.10 can no longer join.

### Fixed
- **Online, the laps of Tokyo Megaplex**: a lap you had ridden could go uncounted. You then had one more to ride than the others, and lost your place. It happened when the game moved the rider to another path at the very moment they passed the lap's checkpoint. That checkpoint now counts.
- **Online, a room that no longer plays in teams**: after a Showoff in teams, the names of the teams stayed over the starting line when the host chose another event.

### Changed
- **Showoff in teams**: your score, at the top right, is in the colour of your team. When you watch, it is in the colour of the rider you follow.
- **RECORDS** is simpler: four tabs, *THIS WEEK*, *TRACKS*, *RIVALS* and *LATEST*, and two filters, *WORLD* and *FRIENDS*. It opens on *WORLD* every time. The *ONLINE* tab is hidden for now and will be back; your riders' ranks are in *PROFILE*, and your points keep counting. The players you raced with are in *PROFILE* too, under *RIVALRIES*.
- **PROFILE**, and the picture *SHARE* copies: *MEDALS* is now called *SHOWOFF MEDALS*, because that is where they come from.

## [0.1.10] — 2026-12-23

A reset in an online Race puts you back where you last touched the course, and riders with a poor connection show close to where they really are. The HUD has the game's own lettering, sharp, and a trick's points fly as in the original game. New: Showoff rooms can play in teams, each rider or team there can have its own clock and you can race the ghost of a leaderboard run. *RECORDS* has five tabs and every player has a profile, and a new challenge starts every Monday. **This version is needed to play online**: 0.1.9 can no longer join.

### Fixed
- **Resets in an online Race**: a reset could put you far back, because only the ground you had ridden counted: after a missed landing, you went back to before the jump. It now puts you back near where you last touched the course, riding or sliding after a fall, and never ahead of it, except over a gap, as in the original game: a reset is no longer a shortcut.
- **The points of a trick flying to the score** moved unevenly on wide screens, fast then slow (up to almost three times the original speed at 21:9). They now follow the original game's path at any screen shape, with any *Race HUD size*.
- **A frame rate limit of 120, 144 or 240, with *VSync* off**: depending on the moment the game started, about a third of the frames came late, by up to one game step (about 17 ms). They now come at even intervals. With *VSync* on, the motion was already even on the screen.
- **The game's maths**: a few calculations (square roots and reciprocals, minimum and maximum) are now made as the console's processor makes them, very small results included, the same on every PC. A run from an earlier version plays back with the maths it was made with, and keeps its place on the leaderboards.
- **RECORDS**: a message about a run (a replay that couldn't be played, for instance) stayed on screen after you chose another run, track or mode.
- **The results of a solo run** came after about 10 seconds of black screen. They now come after about 2, as soon as the run is saved.
- **Steam Deck preset**: on a first start with a `settings.ini` that names none of the presets' settings, the preset is now applied, once.
- **Workshop, *IMPORT***: pressing it several times on a controller opened several file windows, and a large picture held the launcher while it was read. There is now a single window, and the launcher keeps running meanwhile. The same goes for the search for your disc image.
- **Online, a player with a poor connection**: when a player's game froze or their messages came late, the others could see their rider tens of metres from its real place, falling over and over or going through the snow. It now keeps riding, and stays much closer to where it really is: in our tests with messages 0.8 seconds late, the typical distance went from 25 metres to less than one.

### New
- **TEAMS**, in the settings of a Showoff room of 4 riders or more: two teams, or three with 6 riders. Every rider's score counts for their team, and a team with one rider fewer counts its best score twice. The teams' scores are shown during the run, the results are given by team, and the team podium comes after them. Races have no teams.
- **CHECKPOINTS**, in the settings of a Showoff room: who gets the time of a checkpoint. *Your own*: each rider gets the time of the checkpoints they pass, as when riding alone; a rider out of time stops and watches, and the others ride on. *Your team's*, in a room with teams: one clock per team; the first rider of the team at a checkpoint gives its time to the whole team, the other teams get nothing from it, and at 0 the team stops together. *Everyone's*: one clock for the whole room, as in 0.1.9. When another rider adds time to your clock, you see it, with their name. A room starts with *Your own*; turning *TEAMS* on sets *Your team's*, and you can change it.
- **FLAKES** has the same three choices: with *Your team's*, a snowflake taken by a teammate is gone for your team only. *Everyone's* is the new name of *Shared*. *Your own* is the default, with teams too.
- **RACE GHOST**, in *RECORDS*: ride a Time Challenge or a Showoff run against a run of the leaderboards, shown as a ghost, with its tricks and its falls where the run had them. Its name and distance show over it, an arrow points to it when it is off screen, and for a moment at each checkpoint and every 500 m, the race clock shows your gap (the score does in a Showoff). It makes no sound. Its marker, its colour and its trail are in *Ghost*, in the account menu.
- **RECORDS in five tabs**: *THIS WEEK* (below), *LATEST* (the newest bests, and who passed you), *TRACKS* (the first of every track, your place, and the gap to the rider to beat), *RIVALS* (you against the rider to beat on each track, the closest first) and *ONLINE* (every player's rider rank, points, medals and finals in online events).
- **After a solo run**: who you just passed, and who is next.
- **PROFILE**, yours and that of the players you meet: ranks, medals, places and best runs on the leaderboards.
- **SHARE**, in your profile: a picture of it is copied, to paste where you like.
- **THIS WEEK**, the first tab of *RECORDS*: a new challenge every Monday, on another track, *Showoff* and *Time Challenge* in turn. It has its own leaderboard, with the week's best runs to *WATCH*, and shows your place this week after a run. The first one, a Showoff on Garibaldi, is already open. The winner shows *WEEKLY WINNER* on their profile for the week after.
- **SUPPORTER**: a mark on the profile of the players who support the project on Ko-fi.
- **The replay's cameras when you watch a race**: *Triangle* (or *Y*) goes through them, then back to the race's own camera, as a spectator and after your own finish. The one you choose stays when you switch rider.

### Changed
- **The online pages have a new look**, with the lettering of the game for the titles, the scores and the times: the home page, the Workshop, *RECORDS*, *PROFILE*, the room, the track vote, the results and the podium.
- **WORKSHOP**: the rider you dress stands in the middle, with the one before and the one after on each side; go from one to the next with *LB* / *RB* (hold to go faster) or a click. The pictures of the outfits are twice as high, the camera moves closer to the part you are trying, and *CUSTOM* shows your designs worn by the rider.
- **The riders' ranks** are written in their own colour everywhere, and a new rank has its moment: the bar fills up, then the new name lights up.
- **GET READY**, before each race of an event, shows the sky of the track.
- **No more REMATCH vote at the end of an event**: after the results, the podium shows, then everyone is back on the room's starting line together. *BACK TO ROOM* takes you there sooner.
- **HUD texts** use the game's own lettering, redrawn sharp at any resolution, with its shadow, when *HD HUD* is on: in the race, after the finish and in the game's menus; the *Original Xbox* preset keeps the original letters. In every preset, the trick names are a tenth smaller, so that their lines no longer touch.
- ***Skip launcher next time*** is now called *Skip launcher*. Nothing else changes.
- **A run that isn't on the leaderboard** says why: *Over the 8:20 limit · not posted*, or *Not counted · run from an older version*.

## [0.1.9] — 2026-12-19

The other riders' Uber tricks are the right ones, a Showoff's snowflakes no longer vanish without anyone having them, legs no longer vanish behind the start gate's glass and any controller the launcher reads works in the game. New: the host has a *START* button, you can watch the runs of the leaderboards and the Workshop has normal maps and gloss for your designs. **This version is needed to play online**: 0.1.8 can no longer join. The offline game's races play out exactly as in 0.1.8; the start gate's glass and the controllers are fixed there too.

### Fixed
- **Online, other riders' Uber tricks**: an Uber done by another player was drawn as a rider getting up from a fall, then as a plain jump. The game only loads these animations for riders with a controller on your own computer, and plays the first one it has when one is missing. They are now loaded for every rider of the race. The scores were right.
- **Online, the snowflakes of a Showoff**: each game decided alone who had taken a snowflake, so one could vanish for you without anyone having it, or stay once taken. A rider's own game now decides for its rider.
- **Online, names over the riders** were missing as soon as *Render scale* was not 100%, and the waiting line of the loading screen was squashed on ultrawide screens.
- **Legs behind the start gate's glass**: at the start of a race, the part of a rider behind the gate's glass was not drawn ([#28](https://github.com/GiZcesi/OpenTricky/issues/28)). The glass was drawn before the riders, together with its opaque frame, and hid them. Everywhere in the game, offline too.
- **Controllers that worked in the launcher but not in the game** (a Steam Controller, for instance): the game now reads every controller the launcher reads, without another tool. Xbox controllers are read as before.
- **Online solo runs, Restart after the finish**: choosing *Restart* once the run was over, or opening the pause menu under the black screen of the end, left the game waiting for good. The run is now kept and sent, and the game closes.
- **Online, resets in a Showoff**: a reset just after a checkpoint gate put the rider back before it, and the gate gave its time again. A gate now pays once, and the resets of a Showoff are those of the original game.
- **Online solo runs** follow the original game again: a Time Challenge starts with a full boost meter, and a reset puts the rider where the original game does.
- **Resets in an online Race**: falling again at the same place could put you back by up to 150 m. A reset now puts you back where you last rode; only if you could not ride on from there, once, about 60 m further back at most.
- **Online, World Circuit**: a rider who had qualified, but did not press *READY* between two heats, was left out of the next one. Everyone who qualified and is connected now races it; *READY* only starts it sooner. A player who joined during a heat could also take the place of one who had just left.
- **Online, a race nobody finishes** could run for half an hour. It now ends 10 minutes after the start.
- **Online, the host's role passing to another player** at the slightest cut of the host's connection during an event. The host now keeps it for 20 seconds, as in the room, and the room's creator takes it back once the race is over.
- **Skip launcher** is turned off once for everyone with this version, and the launcher now always shows after an update. Turn it on again in *Settings > Advanced* if you use it.
- **The update was not offered on the Online page**: a launcher left there now says that a newer version is out.

### New
- **START**: on the starting line, the host can start the event as soon as two riders are ready. Riders who are not ready are named first; they stay in the room and watch.
- **FLAKES**, in the settings of a Showoff room: *Your own* (the default), each rider has the whole track's snowflakes; or *Shared*, one set for everyone, and the first rider there takes it. The starting line says which one the room plays.
- **Your neighbours in the race**: next to your place, the rider just ahead and the one just behind, with the gap, when they are close.
- **RECORDS, a track's leaderboard**: choose a run to see its rider, its board and how far ahead or behind it is, with *WATCH* right there. Every line shows its gap to your own run.
- **WATCH**, on the leaderboards: choose a run in *RECORDS* and your game plays it back, with its replay cameras. A replay shows the rider, the board and the outfit; the colours and designs made in the Workshop are not in it.
- **Add a friend without leaving the room**: *ADD FRIEND* is on a player's card of the starting line, and on the lines of the results.
- **WATCH, in a room** where an event is under way, stays in sight and says from when you can watch.
- **Workshop, normal maps and gloss**: for each part of a design, keep those of the original outfit, take them off, or use your own pictures. The preview shows them, and so do the other players' games.
- **Time played**, on the home page: how long you have played from this launcher, counted from this version on. It stays on your computer.
- **SOUND**, in the account menu: the volumes of the online games, apart from those of your offline save.
- **DISCORD** at the foot of every page of the launcher.

### Changed
- **The Showoff leaderboards start again with 0.1.9**: until now, a reset could give extra time, so the scores of before and after do not compare. Your runs are kept, off the boards; your medals and rank points stay. The Time Challenge boards do not change.
- **Online texts in the game** use the game's own lettering, sharp at any resolution, and are smaller.
- ***PlayStation controllers (experimental)*** is gone from the settings: these controllers always work.

### Known issues
Those of 0.1.8, below, but for the controllers.

## [0.1.8] — 2026-12-16

A round of fixes for online play, from the beta's first races. The other riders no longer flip back and forth after a hit, their trick counter stops when they land, and their falls look as they do in their own game. A reset online brings you back near where you left the track. The room comes back by itself after the results, and the host can remove a player. **This version is needed to play online**: the games now send each other more about each rider, so 0.1.7 can no longer join. The offline game doesn't change.

### Fixed
- **Online, other riders flipping back and forth**: after a hit or a fall, another rider could turn half around and back up to 15 times a second, until its next jump at worst. Each game replays the other riders' controls between two updates from their own games, and a part of a rider's state (its turn and animation after a hit, the foot in front) was never sent: each update put the rider right, and the next step turned it wrong again. That state is now in the updates.
- **Online, another rider's trick counter climbing on the snow**, seen most while watching a race: the counter now stops at the landing, as in that rider's own game. The scores themselves were right.
- **Online, other riders' falls**: a falling rider could stay frozen for a moment, up to 25 m from its real place. The fall is now sent with the updates.
- **Online, Tokyo Megaplex**: the fan threw the other riders a few metres ahead at each pass, then they were pulled back; and at one place of the track, another rider could fall or be reset in your game alone, up to three times in a row. Both now follow the rider's own game.
- **Online, a reset far behind**: a rider who left the track away from the racing line came back at its last point close to that line, up to several hundred metres back. It now comes back at the point closest to where it last rode, among those the game allows for a reset.
- **Online, resets without end**: a rider put back right before a gap, without the speed to jump it, fell in again and was put back at the same place, about every 2.5 seconds, until the player quit (seen at Alaska). Reset again at the same place, a rider is now put back further away, for its speed, then, if it keeps falling, a little further on each time, until it is past the gap.
- **Online, a rider reset by the game** could be put back again and again for 0.8 s in the other players' games.
- **Online, the line shown while the others finish**: in a Showoff, it counted down to a safety limit that had nothing to do with the timer on the same screen. It no longer shows seconds in a Showoff (the timer has them), and in every event it sits in the bottom row, clear of the trick names.
- **Online, the vote after an event** stayed open when nobody voted. It now always closes, and everyone is back in the room.
- **Online, a game left open**: when a player's game couldn't reach the race's host, or loaded too late for the start, it rode alone, then stayed open after the finish without a result. A line now says the race will not count, and the game closes by itself.
- **Records**: *YOUR BEST SCORE* and *You* among the medal marks could show two different Showoff scores. Both now show your run on the leaderboard, and *NEW BEST* after a solo Showoff compares with that run too. A thin line through the selected row is gone.
- **Records, very high Showoff scores** were refused by the online service, whose limit was too low for real runs. The service has accepted them since 15 December, without an update.

### New
- **The host can remove a player** from the room: *REMOVE* on the player's card, between events. The room then stays closed to that account (or to that guest's name), and nothing else happens to the account.

### Changed
- **Back in the room after an event**: once the vote is closed, the launcher leaves the results or the podium by itself, after 10 seconds without a key, a button or the mouse (20 seconds at most).
- **Records**: the *SOLO* button of the Online page is now *SOLO RECORDS*, and the page opens on *SHOWOFF*.

### Known issues
Those of 0.1.7, below, and:
- **Online, another rider can look slightly turned for a moment** while it gets up from a fall and, at one place of Tokyo Megaplex, look as if it began to fall, for a third of a second at most.

## [0.1.7] — 2026-12-15

Online play, in public beta, and a steadier offline game. You can race other riders in rooms of up to 6, sign in with Discord (or join a friend's room as a guest), choose each rider's outfit, board and colours or wear your own designs in the new Workshop, and set records on every track's Time Challenge and Showoff leaderboards. Offline, the game's simulation is unchanged: a lamp's halo no longer shows through the scenery above 60 FPS, and a rare loop in the sound engine is stopped. The beta's leaderboards will be reset when online leaves beta.

### Added
- **Online, in public beta** (the launcher's *Online* switch carries a *Beta* label):
  - **Account**: sign in with Discord (OpenTricky asks only for your basic identity: never your e-mail, servers or friends), stay signed in for 7 days, change your rider name (once every 30 days), or join a friend's room as a guest with its code and a name, without an account. Only the latest version is accepted: a room opened by another version can't be joined, and the launcher says so.
  - **Rooms**: the hub lists open public rooms with their ping; join by code; create a room (event, 2 to 6 riders, tracks, CPU riders for empty places, public or private, guests allowed or not). Rooms are public by default. The host can change the room's settings or close it. A room whose event is running can be joined for its next event, and you can watch without racing.
  - **Events**: World Circuit (qualifying, semi-final and final, with elimination or, with it off, for fun), single race, and Showoff (everyone on the track at once, live scores; no contact between riders in public rooms). Rooms vote for the track (five tracks or Random, with a roulette between tied tracks), follow the circuit order, or let the host pick. CPU riders race at one level for everyone (*Pro* in public rooms).
  - **The race**: the other riders are drawn where they are now, with their effects and sounds; knockdowns and pushes between players are settled between their games; names float above the riders, clear of the HUD; the intro is cut and the start is shorter; each rider keeps its own voice; the game's cheats are off, and a game whose settings would change the race is refused, with the reason told to the room. A race ends 120 seconds after the first arrival, riders not done being ranked by progress.
  - **After the race**, in the launcher: results, elimination, podium, medals and ranks, and the REMATCH vote.
  - **Records**: leaderboards for each track in Time Challenge and Showoff, and solo play for them; a run counts as soon as it is sent. All boards are open during the beta and will be reset when online leaves beta.
  - **Friends**: friends, requests, invitations and rivalries in both directions (*SOCIAL*); your Discord status and *Ask to Join* from Discord, which you can switch off in the account menu.
  - **Report a problem**: a short report, shown to you in full before it is sent, with folders, user name and IP addresses taken out.
  - **Privacy**: [opentricky.com/privacy](https://opentricky.com/privacy). Online keeps a save folder of its own and never writes to your offline saves.
- **The Workshop**: for each rider, the board (its type, which gives the game's stats, and its drawing, from every rider's drawings of that type, each on its own board shape), the outfit (top, bottom, shoes and cap) and the colours (hair, face, outfit, shoes and cap, board), saved per rider. *CUSTOM*: your own designs for the hair, face, outfit, shoes and cap, or board (export the texture with its guide, edit it in your picture editor and see each save on the rider, or import a PNG). The other players see your look and your designs in the room and in the race: the designs of the rider you take into a room are sent to the online service for them (a guest's are not).

### Fixed
- **Above 60 FPS, a lamp's halo shown through the scenery**: the game keeps each halo's latest answer from the graphics card under the pool slot of its light, and the lights in view change slots (about 4,000 times in a race), so a halo could be handed another light's answer: shown through a hill for a couple of frames while a visible street lamp went out. The answers are now kept under the light itself, and forgotten after a second without a test. Above 60 FPS only; nothing else of the picture changes.
- **A rare loop in the sound engine**: given a broken voice list, the sound engine could trap again and again on one of the console's sound routines (255 times in a single frame in the one case seen, online), which can cut the sound for about a quarter of a second. It was never seen in normal offline play. The sound engine now waits at the pending call instead of sending the next one over it.

### Improved
- **Launcher**: when its window is scaled, it no longer rebuilds its pictures on every frame. Its window can't be made smaller than 1280 × 720, where every text still reads (960 × 600 before). A disc image path too long for its box keeps its file name whole, its folders shortened with an ellipsis.

### Known issues
- **Online has not been tested on Linux, the Steam Deck or AMD graphics cards.** The offline game runs there as before.
- **Other riders are shown where they are predicted to be**: after a sudden change (a jump, a fall, a hard hit), a rider can look a little off its real path for a moment, on a wall for instance.
- **The place shown can stay put for a few seconds** where the game's own progress measure doesn't advance (a stretch of Garibaldi), as in the original game.
- **In the Workshop, SHOES & CAP** can also hold glasses, masks and gloves, depending on the rider.
- **Without VSync, above 60 FPS**, motion is less even than with *VSync* on, even at a higher frame rate, and most of all with *Frame rate limit* at *Unlimited*: keep *VSync* on (the default). To be improved in a later version.
- **Controls above 60 FPS** respond one game step (about 17 ms) later than at 60: *Frame rate limit* at *60 (Xbox)* gives the original game's exact timing.
- **A game started on a 60 Hz screen** (with *Match screen*, or with *VSync* on or *Adaptive*) doesn't follow a faster one: moved to it, or with the screen switched to a higher rate, it stays at 60 FPS. Restart the game there (the help of *Frame rate limit* now says so).
- **Controllers**: Xbox-style (XInput) ones work natively, and the DualShock 4 and DualSense with *PlayStation controllers (experimental)*. For others, use Steam Input or DS4Windows, and choose *PlayStation modern* or *PS2 original* in *Button style*.
- **Proton Experimental** (Linux, Steam Deck) may run slower: try Proton 10 or PortProton.
- **Screens that don't report their refresh timing** (the Steam Deck, some laptops): at 60 FPS on 60 Hz, frames can queue up and reach the screen later than in 0.1.3.
- ***Smoother terrain seams*** leaves a few of the original game's seams visible, and adds work for the processor on every frame.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.6] — 2026-11-13

A faster graphics pipeline: above 60 FPS the game no longer waits for the graphics card's answer on each light halo, and each draw costs the translation to Direct3D 11 less. Against 0.1.5, with the same settings, the heaviest scenes show up to 56% more frames per second without a frame rate limit, and on a 240 Hz screen they now hold 240 FPS where 0.1.5 fell short. Steadier over a long session: a freeze after hours of play without restarting is fixed. Shaders are built before the first race, the sound no longer crackles when the processor is busy, and at 60 FPS on a 60 Hz screen the controls answer about 5 ms sooner. Above 60 FPS, the trail in the snow and the rider's snow sprays follow the board as it is drawn, and a rider the game moves or turns at once no longer slides there. Also fixed: a draw command that could be read half-written, a game moved to a 60 Hz screen, the colours of 16-bit textures, and errors that said nothing. The launcher now explains what *VSync* Off costs. No setting changes.

### Fixed
- **A freeze after hours of play**: each time a track was unloaded, a part of it stayed in the game's memory (from about 18 KB on Garibaldi to about 156 KB on Elysium), because the code that frees it had been left out of the recompilation since 0.1.0. After hours of races without restarting the game, that memory ran out, and the game could freeze or crash (seen while loading Alaska). That code now runs, as in the original game, and the game's memory stays level however long you play.
- **A trick name written past its memory** (in the original game's code): to show some trick names (on the Showoff results, for example), the game set aside room for the letters but not for the zero that ends them, and with names of some lengths it wrote two bytes past that room, over the memory next to it. It now leaves room for it. Nothing on screen changes.
- **A draw command read half-written**: the game's fast routine for simple render states moved the push buffer's write position before writing the command behind it. On the console the GPU only reads up to the position it is given at each kick, so the order didn't matter; OpenTricky translates everything below the write position as soon as it moves. Above 60 FPS, about one to three times in a million frames, it read the batch's last two words before they were written: the render state the game sent (an alpha reference, a blend factor, a depth test) was lost, and a few draws could get the wrong one for a frame. Never seen on screen. The routine now writes the command first and the position last, as every other writer does.
- **Frames that miss a refresh when the frame rate drops** (with a frame rate limit above 60): OpenTricky draws extra frames on a steady beat between the game's steps. When a frame took longer than one beat, the beat before each game step was left empty, rather than risk showing that step late: the picture before it stayed on screen for one more refresh, and after a frame that came in late, for two. That beat now stays empty only when the game step's own picture would otherwise slip to the next one; that picture can reach the screen up to half a beat later than before. The game's steps don't change.
- **Above 60 FPS, the trail in the snow and the rider's snow sprays** (puffs, sprays and powder): the game lays them at each step, from where the board is at the newer step, while the board is drawn between two steps. They ran a little ahead of the board, and in turns the trail's bright band could stick out in front of its nose. They now follow the board as it is drawn. At 60 FPS, nothing changes.
- **Above 60 FPS, sudden moves**: when the game moves a rider at once in a single step, or turns their feet or board sharply in a single step (at the start and the finish of a race, and in some tricks), the frames in between slid from one to the other, through positions and poses the game never shows. The rider now changes at once, as at 60 FPS; with *Smoother legs in turns*, the smoothing starts again from the new pose. The rivalry icon above that rider moves with them. At 60 FPS, nothing changes.
- **A game moved to a 60 Hz screen** (with *Frame rate limit* at *Match screen*, or at a limit above the screen's with *VSync* on or *Adaptive*): whether to draw frames in between was decided only when the game started. Started on a faster screen and then moved to a 60 Hz one (or with that screen switched to 60 Hz), the game kept drawing frames in between at 60 a second: up to one game step of extra delay, for no extra frame. It now plays as at 60, with the original game's timing, and goes back above 60 when the screen does.
- **16-bit textures** (always on, in every preset, *Original Xbox* included): their 5- and 6-bit colours were rounded down when widened to 8 bits, so nearly half of the values came out one level in 255 too dark (on the ground, the snow and the rocks). They now get the nearest value: a change too small to see, but the exact colours.
- **Errors that said nothing**: when Direct3D 11 couldn't start (or the graphics card doesn't offer feature level 11_0), the game showed a black window and was then reported as frozen; when the graphics driver stopped during play, the picture stayed frozen without a word. The game now writes a bug report and says what happened, in a message when started on its own and on the launcher's *LAST SESSION* screen when started from the launcher. The launcher, when it can't start itself (without OpenGL 3.3, for example), says so in a message instead of closing or crashing. And PLAY no longer stays greyed out when one of the launcher's pictures can't be read: it depends only on the disc image.
- **Graphics states, a latent defect**: a few drawing paths (2D among them) recognised a state they had already built by a 32-bit checksum alone, so two different states could, in very rare cases, be taken for each other. The whole state is now compared. No effect on the picture was seen.
- **Recompiled code, latent defects**: a few instructions are now translated as the original code runs them (the carry a shift leaves for a following add or subtract with carry, a sign extension from a 16-bit register, the high half of a float-to-integer conversion), and a kernel call the sound library can make now runs the game's own routine instead of treating it as Windows code. None of them changed anything that is played.

### Improved
- **Light halos no longer slow the game above 60 FPS**: the sun's glare, lamps and coloured lights each ask the graphics card how much of them is in view, and the game reads the answer at the start of the next frame, waiting if it isn't there yet, as the original game does. Above 60 FPS, that answer only exists once the whole frame has been translated and drawn, so the game and the translation took turns. Now a halo whose answer hasn't come back gets its own latest answer, as long as it is no more than two game steps old (for an older one, it waits as before), and the game goes on: a halo can fade in or out a frame or two later than before. Only the halos' brightness reads these answers, never the race. At 60 FPS the game waits for the answer, as in the original game, and the draws that come before the question are now sent to the graphics card in batches, as they are made, so the answer comes back sooner; the commands and their order are the same.
- **Draw translation**: each draw now costs the translation less. A draw's vertex streams are ordered in one pass instead of one search per stream, a texture lookup that repeats the one just made is reused, a texture already bound isn't bound again, and the translation's switches are worked out once per frame instead of at every draw. Same draws, same picture.
- **Without a frame rate limit**: OpenTricky now judges whether to draw one more extra frame before a game step by how long recent frames took and how much that varied, instead of stopping, then waiting idle, as soon as that frame could end after the step was due; a game step can run a little later than before. And the game in the zip is built with link-time optimisation. Against 0.1.5, with the same settings, in the heaviest scenes (Mesablanca and Pipedream in Showoff, Pipedream in the sun, Aloha Ice Jam in Showoff): 49 to 56% more frames per second without a frame rate limit, and 23 to 35% higher 1% lows; on a 240 Hz screen, Mesablanca and Pipedream in Showoff, Pipedream in the sun and Aloha Ice Jam in Showoff now hold 240 FPS (0.1.5 didn't), with 91 to 99% fewer frames shown twice; Garibaldi (Race) holds 240 FPS with both versions. Your gains depend on your PC.
- **Input delay at 60 FPS on 60 Hz and 120 Hz screens** (in fullscreen, when the game's frames are flipped on their own): the game's frame timer and the screen's refreshes don't run at exactly the same rate, so the time from a frame being ready to the refresh that shows it drifted over each cycle, by up to a whole refresh on a 60 Hz screen. The timer now follows the refreshes, and that time stays short: about 5 ms less input delay on a 60 Hz screen, with a steadier rhythm, and about 2 ms less on a 120 Hz screen. At 240 Hz and above, nothing changes. Same game steps in the same order; only the moments they come move.
- **Shaders built before the first race**: the first time the game needs a shader, OpenTricky builds it for Direct3D 11, then keeps it on disk; on a new install, those builds came during the first races, often right at the start, as short stutters. The zip now comes with a list of the shaders the races use, built in the background in the menus at the first start (a few others are built there too, the first time). In our tests, no shader was built during a race.
- **Sound when the processor is busy**: the game asks for two of its threads, the sound stream among them, to run ahead of the others; those requests never reached Windows, and now do. In our tests, with the processor kept fully busy by other programs, the sound no longer crackles.
- **VSync in the launcher**: with *VSync* at *Off*, a line under the setting says what it costs (uneven motion and tearing) and that *On*, the value of every preset, adds very little input delay.

### Known issues
- **Without VSync, above 60 FPS**, motion is less even than with *VSync* on, even at a higher frame rate, and most of all with *Frame rate limit* at *Unlimited*: keep *VSync* on (the default). To be improved in a later version.
- **Controls above 60 FPS** respond one game step (about 17 ms) later than at 60: *Frame rate limit* at *60 (Xbox)* gives the original game's exact timing.
- **A game started on a 60 Hz screen** (with *Match screen*, or with *VSync* on or *Adaptive*) doesn't follow a faster one: moved to it, or with the screen switched to a higher rate, it stays at 60 FPS. Restart the game there (the help of *Frame rate limit* now says so).
- **Controllers**: Xbox-style (XInput) ones work natively, and the DualShock 4 and DualSense with *PlayStation controllers (experimental)*. For others, use Steam Input or DS4Windows, and choose *PlayStation modern* or *PS2 original* in *Button style*.
- **Proton Experimental** (Linux, Steam Deck) may run slower: try Proton 10 or PortProton.
- **Screens that don't report their refresh timing** (the Steam Deck, some laptops): at 60 FPS on 60 Hz, frames can queue up and reach the screen later than in 0.1.3.
- ***Smoother terrain seams*** leaves a few of the original game's seams visible, and adds work for the processor on every frame.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.5] — 2026-11-02

Faster when the processor is the limit, and a round of fixes: the sun's glare when the graphics card falls behind, the game's videos, split screen at *Draw distance Max*, camera cuts above 60 FPS, the scene after the finish line on screens wider than 16:9, *Find my disc image*, the launcher's tidying and F12 in a read-only folder. Two new settings: *Weather* and *PlayStation controllers (experimental)*. *Smoother legs in turns* catches up without a jump above 60 FPS, and is now Off in the *Steam Deck* preset.

### Fixed
- **The sun's glare** (always on, in every preset, *Original Xbox* included): to know how much of the sun shows, the game asks the graphics card and waits for its answer. When the card fell behind (a high frame rate limit with a heavy graphics load), OpenTricky stopped that wait too early, and the sun's glare and rays dropped out on some frames (on Pipedream, for example). The card now gets as long to answer as in the original game. Where the sun is in view, this wait can cost frames per second when the graphics card is the limit (see *Known issues*).
- **The game's videos** (always on, in every preset, *Original Xbox* included): OpenTricky showed their frames on a timer of its own, about 40 times a second and unevenly, though they are made at about 30 frames per second. Each frame now goes to the screen when the game finishes it, as in the original game: on a 60 Hz screen, in our tests, almost every frame stays on screen for two refreshes (about a third did in 0.1.4).
- **Split screen at *Draw distance Max***: with two players, the game could write new graphics commands over ones that weren't drawn yet, because its own check for this never saw where the drawing had got to. The picture then lost one or two of its colours, race display included, and could turn to a single colour. That check now works, and the game waits.
- **Camera cuts above 60 FPS**: when the game cut from one shot to the next over a short distance (at the start of a Showoff, for example), the picture slid from one shot to the other for a few frames. It now cuts, as at 60 FPS.
- **Screens wider than 16:9, after the finish line**: the scene the game plays there is shown as on a 16:9 screen, in a 16:9 frame in the middle. The camera used to step back and narrow its view for the wider screen: it could end up inside the scenery (seconds of a single colour), and the shots were cropped (heads cut off). The Top 5, the results and the replay stay wide, as in 0.1.4; the race itself doesn't change. The game's 3D sounds are placed from the game's own camera, as on a 16:9 screen, and above 60 FPS a race no longer starts with the rider looking bigger for a few frames.
- **The first frame after a change of frame**: when the picture switches between a frame in the middle of the screen and the full width (at the end of a race's intro, and after the finish line on screens wider than 16:9), that first frame is drawn for its new shape, not stretched or squeezed.
- ***Find my disc image***: choosing a disc image from the list could crash the launcher. With many disc images found, the list now scrolls inside the window instead of running past its edge. In the launcher's lists, with a controller or the keyboard, the selected line always comes into view, and a press never acts on a line you can't see.
- ***Smooth edges (SMAA)* under Wine 9.0**: Wine 9.0's shader compiler refused SMAA, so the game ran without it. It now builds there too; on Windows, the shaders are the same as before, byte for byte.
- **A shader that fails to build** (as can happen under Wine or Proton) is tried once, instead of again at every draw, which could slow the game to a crawl. What it would have drawn is left out, as before.
- **A pause just before the first race of a session**: the game drew its button icons at the start line, on the thread that feeds the graphics card. They are now drawn in the background when the game starts.
- **Launcher, files next to `OpenTricky.exe`**: since 0.1.2, each start removed any `SSX Tricky.exe`, `ui` folder or `THIRD-PARTY-LICENSES.txt` there by name alone, to tidy up after 0.1.1, and went through folder links (junctions) to do so: files of those names that weren't OpenTricky's could go. Now a file goes only when it is byte for byte one of 0.1.1's, nothing is deleted through a link, and anything else stays.
- **Launcher, `bin` as a folder link** (the program moved to another drive): a failed update or *Restore*, or one undone at the next start, no longer removes the link, which left the launcher with an empty window.
- **Screenshots (F12)**: when the folder of `OpenTricky.exe` can't be written (in *Program Files*, for example), they go to `Documents\My Games\SSX Tricky\Screenshots` instead of failing.
- **The screenshot `.txt`** shows `settings.ini` when the game's folder has accents in its name (it said *not found*), and says so when a start doesn't use `settings.ini` (for example, with a disc image given on the game's command line).
- **GPU wait at 60 FPS with *VSync* on**: a signal left over from the previous frame could end the wait at once and keep a processor core busy until the graphics card was done (in our tests, it ended most of these waits). The signal is now cleared before each wait, and a wait woken too early waits for its own frame.
- **System code**, two latent defects: a wait longer than about 49 days was cut short (a wait meant to last for ever ended after about 18 days), and a disc file's name could be written past the end of a buffer too short for it (the game's own buffers are long enough).

### Improved
- **Speed, when the processor is the limit**: the part of OpenTricky that turns the game's graphics commands into Direct3D 11 does less work for the same picture. It no longer sets again what the graphics card already has, keeps more of what it has built (shaders, samplers, the work of *Smoother terrain seams*), and reuses its vertex memory instead of asking the driver for new memory each time it fills up. On our test PC (Core i7-12700, GeForce RTX 4070 Super, 3440 × 1440, the same settings for both): without a frame rate limit, 24 to 31% more frames per second than 0.1.4 on average and 9 to 29% higher 1% lows (Garibaldi Race, Pipedream Freeride in the sun, Pipedream Showoff); on a 240 Hz screen, 240 FPS held on Garibaldi Race, Snowdream Showoff and Elysium Showoff (0.1.4: 237 on Elysium), but not on Pipedream (see *Known issues*). Not measured on a Steam Deck.
- ***Steam Deck* preset**: *Smoother terrain seams* and *Lightmap smoothing*, two options that add work for the processor and the graphics chip, are now Off, and so is *Smoother legs in turns* (see *Changed*); its *Weather* is *PS2*. Settings that matched the *Steam Deck* preset move to its new values at the update; settings changed by hand stay.

### New
- **Weather** (*Graphics*, under *Snow look*): when it snows (only outside races and with one player: always on Snowdream, on some visits to Merqury City), *PS2* leaves out the thick fog the original game adds to the snowfall, which the PS2 version doesn't have: the night sky and the distant slopes stay in view, shadows fall as in clear weather, and Garibaldi, Elysium and Untracked get no weather, as in the PS2 version. The falling snow itself is the original game's. *PS2* in *Recommended* and *Steam Deck*; *Original Xbox* keeps the original fog (*Original*). A 0.1.4 `settings.ini` gets the value of its preset, or of the closest one.
- **PlayStation controllers (experimental)** (*Controls*, Off by default, in no preset): a DualShock 4 or DualSense works without any other tool, and with *Button style* *Auto* the game shows PlayStation buttons. With it On, each controller keeps its player until it is unplugged; Off, controllers are read exactly as before. Leave it Off with Steam Input, DS4Windows, or Steam open with its PlayStation support: they already make the controller work, and it would be read twice.

### Changed
- ***Smoother legs in turns*** (*Settings → Advanced*): On in *Recommended*, Off in *Original Xbox*, and now Off in *Steam Deck*. The smoothing averages the legs and the board over a few game steps, so they show a little behind the game and, after each jump, landing or trick, have to catch up with it. Above 60 FPS, they now catch up over one game step, neither jumping back in a single frame nor sliding. At 60 FPS that catch-up is still a single frame, so the *Steam Deck* preset keeps the game's own pose, as *Original Xbox* does and as in the original game. Settings that matched *Steam Deck* move to Off at the update; settings changed by hand stay.
- **Old files next to `OpenTricky.exe`** that aren't exactly 0.1.1's (an `SSX Tricky.exe` from 0.1.0, for example) now stay where they are: delete them yourself if you don't need them.

### Known issues
- **Controls above 60 FPS** respond one game step (about 17 ms) later than at 60: *Frame rate limit* at *60 (Xbox)* gives the original game's exact timing.
- **Controllers**: Xbox-style (XInput) ones work natively, and the DualShock 4 and DualSense with *PlayStation controllers (experimental)*. For others, use Steam Input or DS4Windows, and choose *PlayStation modern* or *PS2 original* in *Button style*.
- **Proton Experimental** (Linux, Steam Deck) may run slower: try Proton 10 or PortProton.
- **Screens that don't report their refresh timing** (the Steam Deck, some laptops): at 60 FPS on 60 Hz, frames can queue up and reach the screen later than in 0.1.3.
- **Pipedream on a 240 Hz screen**: on our test PC, it doesn't reach 240 FPS: about 230 in the sun and 224 in Showoff (0.1.4: 221 and 203). Where the sun is in view, the game waits for the graphics card to know how much of the sun shows, as the original game does; when the card is the limit, the frame rate drops there.
- ***Smoother terrain seams*** leaves a few of the original game's seams visible, and adds work for the processor on every frame.
- **Steam Deck with a power limit**: a player found that 0.1.4 needs more power than 0.1.3 for the same frame rate. Not measured on a Steam Deck with 0.1.5.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.4] — 2026-10-29

The first stable release: everything since 0.1.3, with evenly paced frames, an HD race display, new graphics options and a round of fixes to the picture and to stability.

### Fixed
- **Flicker**: the lattice towers and the speaker pole on Garibaldi, and the lit windows of Merqury City, no longer flicker.
- **Race display above 60 FPS**: the rival icon stays on its rider; the Tricky meter spins at the original speed instead of too fast (up to 2.3 times as fast at 144 FPS in our tests).
- **Tricky meter at any *Race HUD size***: the gauge stays in one piece, and its letters stay on it, when it bounces or a trick's points fly past.
- **Pause menu with *HD HUD***: the pause screens look as in the original game, like the screens after a race; the HD display comes back on the first frame after the pause.
- **Stutter from the log file**: the game's log is now written in the background, and its periodic diagnostics are left out of it, so it causes far fewer slow frames in a race (in our tests, about three quarters fewer frames over 8 ms).
- **Thin lines** (cables, wires) keep their width at high resolutions; the **Replay** panel reaches both edges on ultrawide screens; **trick names** are centred on their button icons.
- ***Look like the Xbox***: its fixes (fog volumes, lens flares, board tops, colours) are now always on, and the setting is gone.
- **Rare freezes and crashes**: when the game has no room left for a rider's model or shadow, that piece is skipped instead of freezing the game; a disc image the game can't start from gives a message instead of a crash. Fixes to the game's internal clocks, the sound and some translated code.
- **`settings.ini`** is fully written before it replaces the old file; *PLAY* says when the settings can't be saved. Disc images and folders with accented names now open when Windows is set to use UTF-8.
- **Screenshots (F12)** keep your window's size and no longer overwrite each other in the same second; a `.txt` beside each one notes the track and your settings, without your folder names. *Shift+F12* saves a burst.

### Improved
- **Frame pacing**: at 60 FPS with *VSync* on, on a 60, 120 or 240 Hz screen that reports its refresh timing, almost every frame stays on screen for the same time, at the cost of a few milliseconds of delay (in our tests, about 3 ms on a 240 Hz screen, more on a 60 Hz one). On a screen above 60 Hz, *Match screen* follows the screen's exact refresh rate, with less delay than 0.1.3 (in our tests, 1 to 2 ms less on a 240 Hz screen); on a 60 Hz screen, it runs at 60 FPS, like *60 (Xbox)*. Above 60 FPS, with a frame rate limit, frames are evenly spaced when your PC keeps up, and each one shows the game at the time it reaches the screen, so motion stays smooth.
- **Riders** are always drawn with their most detailed model.
- **Texture filtering** is *16x* in *Recommended* and *Steam Deck*.
- **Launcher**: shorter help and the same clear focus ring on every control; every connected controller works in the launcher, not only the first one; *Find my disc image* (click the disc label or the drop area to pick from the SSX Tricky (USA) disc images found on this computer); the window's shape stays between 16:10 and 2:1 when you resize it (at least 960×600); *PLAY* says when the game is already running or when Windows won't start it; dropping a file that isn't a disc image shows a message; the launcher goes through all ten track themes before repeating one.
- **Updates**: a *Check now* button; *Cancel* stops the download and changes nothing. An update or a restore cut short is put right at the next start: finished if every file was already in place; otherwise undone, so the version you were using comes back as it was.
- **About and licences**: *About OpenTricky* now credits xboxrecomp, xemu, SSX-Library, SMAA and the HUD art; `THIRD-PARTY-LICENSES.txt` also includes the licences of the game's third-party code, not only the launcher's.
- **Launcher look**: clear status labels for your disc image and for updates, sharper buttons and panels on every screen.

### New
- **HD HUD** (*Graphics*): the race display in HD. HUD art by Bl4ckH4nd.
- **Render scale** (*Display*, 50 to 200%); **Lightmap smoothing**, **Snow look** and **Shadow softness** (40 to 150%) in *Graphics*; **Smoother terrain seams** in *Advanced* (the seams are cached instead of being worked out on every frame). Most new options show a preview in the launcher.

### Changed
- **Release zip name**: `OpenTricky-<version>-win64.zip` (no `-unstable`).
- *Update channel*: *Unstable* is now *Beta*. *Smoother legs in turns* is no longer experimental.
- **Shorter setting names**: in *Frame rate limit*, *The screen's refresh rate* is now *Match screen* and *60 (as on Xbox)* is *60 (Xbox)*; in *Race HUD size*, *Like the Xbox (stretched)* is now *Stretched (Xbox)*; in *Texture filtering*, *Off (as on Xbox)* is now *Off (Xbox)*; *Save games folder* is now *Save folder*.

### Known issues
- **Above 60 FPS, the controls respond one game step later** (about 17 ms): set *Frame rate limit* to *60 (Xbox)* for the original game's exact timing.
- Only Xbox-style (XInput) controllers are supported natively; with Steam Input or DS4Windows, pick *PlayStation modern* or *PS2 original* in *Button style*.
- **Linux / Steam Deck (Proton):** with Proton Experimental, performance may be lower: if so, try Proton 10 or PortProton.
- **At 60 FPS on a 60 Hz screen that doesn't report its refresh timing** (the Steam Deck, some laptops), frames can wait in a queue and reach the screen later than in 0.1.3.
- *Smoother terrain seams* hides most seams, not all.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.3-unstable] — 2026-10-13

A short release for Linux and the Steam Deck, plus one fix to the music. The very low frame rate under Wine and Proton is fixed, the music now fades as in the original game, and updates are now signed.

### Fixed
- **Very low frame rate on Linux and the Steam Deck (Wine, Proton)**: the game's shaders now run on the graphics card again under Proton, and the soft shadows no longer crash Wine's shader compiler. Reported on GitHub, then confirmed by a player: 60 FPS locked, 120 at most.
- **Music volume changes**: the music now fades down and back up over one second (under the announcer's voice, on the results screen, in the menus) instead of jumping at once, as in the original game. This was a translation error of the port.

### Improved
- **Steam Deck preset**: the launcher applies it by itself at the first start on a Steam Deck.

### New
- **Signed updates**: the launcher checks the signature of the downloaded zip. A zip that isn't signed, or that was modified, is refused.
- **What's new** panel of the launcher: read from `whatsnew.txt`.

### Changed
- **Release zip name**: `OpenTricky-<version>-unstable-win64.zip`. The launcher matches a signed zip to its release by the version number.

### Known issues
- **Above 60 FPS, the controls answer one game step later** (about 17 ms): set *Frame rate limit* to *60* for the original game's exact timing.
- **Linux / Steam Deck (Proton):** 0.1.3 fixes the very low frame rate under Wine/Proton. The game now runs smoothly on Linux. With Proton Experimental, performance may still be lower: if so, try Proton 10 or PortProton, and report it with your logs.
- Only Xbox-style (XInput) controllers are supported natively, so *Button style: Auto* shows Xbox buttons.
- **5.1 surround** is not yet tested on real 5.1 speakers.
- **Smoother legs in turns** is experimental.
- **Terrain**: some pieces of terrain show visible seams, as in the original game.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.2-unstable] — 2026-10-11

A round of fixes that bring the game closer to the original game: the "melting" snow, the Showoff snowflakes, the crowd and voices at the end of a race, the stretched picture at the start, long sessions. Also: the HUD at high frame rates, Start during the intro, VSync *Adaptive*, saves in folders with accents, private crash reports, a new *Save profile* with everything unlocked, and a launcher that tells you when a setting does nothing. The game now lives in a `bin` folder.

### Fixed
- **"Melting" terrain**: on Snowdream especially, the snow could look deformed or smeared and your rider sink into it. The start of the 3D scene inherited the size of the last HUD element drawn, so the *Race HUD size* setting leaked into the scenery. HUD scaling now never touches the 3D scene. This was a defect of the port, not of the original game.
- **Showoff snowflakes**: they could almost never be collected, because of a wrong collision check in the port. Fixed, as in the original game.
- **Crowd and ambience above 60 FPS**: the crowd, its chants and the track ambience were cut above 60 frames per second, most noticeably in the end-of-race cinematic. They are back, as in the original game. You may hear more ambience in races than before: that is the original.
- **Rider's voice in the end-of-race close-up**: the rider now speaks during the close-up, as in the original game.
- **Stretched picture at the start of a race**: skipping the trick screen while it opens no longer shows the picture stretched while the black bars slide away.
- **Long sessions**: after about five events in a row without quitting, the game ran out of room to open its disc files. The next track loaded without its world (or with parts missing), then the game crashed. Files are now closed properly.
- **Original behaviour restored**: three small things the port had lost (how a rider is put back on the track, one collision case and one safety case). In some situations an AI rider may be put back slightly differently than before, as in the original game.
- **HUD speed at high frame rates**: the race HUD and the race menus now run at the right speed above 60 FPS, as at 60.
- **HUD jumps during a trick**: the score, the boost and the Tricky meter no longer jump back to their old position for a frame or two.
- **Start during the intro videos**: after the EA logo, a press of Start (Enter on the keyboard) could be missed now and then on some PCs, because the video waited on the graphics driver. It is now seen at the first press. The EA logo itself can't be skipped, as in the original game.
- **VSync *Adaptive* tears less**: it only tears when the game stays slow for a while (about half a second); a load or a one-off hitch never counts. *On* and *Off* are unchanged.
- **Folders with accents**: with a save folder or a game folder whose name has accents or other letters outside English, saves could fail, or go to a wrongly named copy of the folder. Paths are now handled in full. Saves that 0.1.1 wrote to such a copy are **copied** to the right folder at the first start, only when the right folder has no saves yet; no file is replaced, moved or deleted, and the old folder stays as it is.
- **Wine and Proton (Steam Deck, Linux)**: the game could freeze before the first picture, or crash when you pressed *Play*, when Wine had already taken the memory area it needs. It now picks another one. Not confirmed by a player on a Steam Deck or Linux yet. Nothing changes on Windows.
- ***Skip launcher next time*** with a disc image the game can't use: the launcher and the game no longer reopen each other. The launcher shows up with "The game could not use this disc image" and what to do.
- **Cross and Start always have a key**: the launcher won't leave their keyboard key empty, and if `settings.ini` has no key for them, the game uses Space or Enter (when free) and says so in the log.
- **Keys of the game window**: *Alt+Enter* (full screen) no longer presses Start, and *Alt+Tab* no longer presses Select. The launcher won't bind F10, F11 or F12 (F11: full screen, F12: screenshot).
- ***Reset tab*** (*Game* tab) no longer forgets your save folder.
- **`settings.ini`**: lines the launcher doesn't know (from a newer or an older version) are kept when it saves, instead of being dropped.
- **Replay help**: Select is now called *SELECT*, as on the PS2, and its lines read *Change Camera* and *Exit*.
- **Crash reports**: folder names, possibly including your Windows user name, could stay in the crash dump (`crash.dmp`) and in `settings.txt` / `log.txt`. They are now removed in every form, and the names you chose (disc image, save folder, HD pack folder) are hidden; the names of the game's own files stay.
- Known issues listed for 0.1.1 that are now fixed: the doubled picture at the start of a race, the replay help calling Select *BACK*, and most of the presses of Start ignored during the opening logo video (the rest came from the EA logo, which can't be skipped in the original game either).

### New
- **Save profile** (launcher, *Game* tab): *My save* (your own progress, as before) or *Unlock all*, a separate save with everything unlocked (the game's own unlock cheat), kept in an `UnlockAll` folder inside your save folder. Your own save is never touched; back on *My save*, your progress is there as you left it.
- **Shader cache**: compiled shaders are kept on disk (in a `cache` folder next to `settings.ini`), so there are fewer small hitches from the second start on. Anything unusable is simply recompiled.
- **Notes under the settings** (launcher): a short yellow note when a setting has no effect on your screen, or doesn't do what you might think. For example: *Menus* at 4:3, *Field of view* up to 16:9, *Xbox 16:9* menus on a screen narrower than 16:9, a *Frame rate limit* above your screen's rate with VSync, *Show frame rate* in fullscreen, *HD textures* without a pack, *Update channel* while updates are off, a *Resolution* or *Screen shape* that doesn't match your screen.
- **A banner** at the top of the settings when `settings.ini` couldn't be read as written: lines not understood (named), a file from a newer version, no `[Meta] Version` line, or a file that can't be read. The game's log lists the ignored lines too.
- ***Restore*** now asks before going back to the previous version; *Cancel* changes nothing.
- **Signed releases**: the launcher can check a release's signature. It will be used from a later, signed release.
- The launcher's disc check now matches the game's: an *SSX Tricky* (USA) disc image with a changed game program is shown as the wrong disc image, with the reason.

### Better
- **New defaults**: *Speakers* is *Stereo*, and *Smoother legs in turns* is on (*Settings → Advanced*, marked experimental; it changes the picture only). The *Original Xbox* preset turns it off; *Recommended* and *Steam Deck* keep it on.
- **Install folder**: the game is now `bin\SSX Tricky.exe`; the top of the folder keeps `OpenTricky.exe`, `README.txt` and your own files (settings, saves, screenshots, crash reports). **Shortcuts to the old `SSX Tricky.exe` need to be made again** (to `OpenTricky.exe`, or to `bin\SSX Tricky.exe` to start the game straight away). Coming from 0.1.1: install 0.1.2 fresh in a new folder; copy the `Saves` folder (and `portable.txt`) only if your saves were inside the old folder, don't copy `settings.ini` (the new defaults are recommended), then delete the old folder.
- ***Resolution*** lists *Auto* and the sizes of the chosen *Screen shape* only. Changing the screen shape sets *Resolution* back to *Auto*.
- **Presets**: *Original Xbox* now also sets *Race HUD size* to *Like the Xbox*; *Recommended* and *Steam Deck* set it back to 85 %.
- **Key conflicts** in the launcher: the dialog offers *Swap* or *Cancel*.
- **Training**: the loading screen is black with "loading...", like the other loading screens, instead of an Xbox controller picture.

### Removed
- `SSX Tricky.exe` at the top of the folder (now in `bin\`).
- The Xbox controller picture and its labels on the Training loading screen.
- *Use … for both* in the launcher's key conflict dialog.

### Known issues
- **Performance**: frame rate drops when riders collide; Snowdream runs slower than other tracks.
- Only Xbox-style (XInput) controllers are supported natively, so *Button style: Auto* shows Xbox buttons.
- **Steam Deck and Linux** (Proton): 0.1.2 should start there now, but no player has confirmed it yet, the *Steam Deck* preset included.
- **5.1 surround** is not yet tested on real 5.1 speakers.
- **Smoother legs in turns** is experimental.
- **Terrain**: some pieces of terrain show visible seams, as in the original game.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.1-unstable] — 2026-10-08

A new launcher, the original PS2 controls, wide screens handled from the HUD to the menus, and a round of stability fixes, including a rare save loss.

### Fixed
- **Saves**: overwriting a save could rarely fail ("Save Failed.") after the old save had already been deleted, losing it. 0.1.0 is most likely affected too.
- A rare **freeze or crash near the finish line**, most likely when the frame rate is not capped: a crowd chant could be picked past the end of its list.
- A rare **freeze at start-up**, on a still or black screen just before the first logo video.
- A rare **freeze on a black screen at the end of a start-up video**. A safety net in the video stream reader stays in place too.
- The rare **crash while a race loads or during its intro** (a list of computer riders could run past its end). The same guard now covers the list of players.
- **Trick book**: rider portraits, chapter pictures and trick thumbnails are shown again instead of red boxes, and so are the trick tutorial's thumbnails.
- The **flash when your rider respawns**: the game's fades now cover the whole screen, in races and in the trick tutorial.
- **Pause panels** reach the edges of the screen in every case.
- **Pieces of scenery** (beams, oversized spectators) that could flash in the wrong place for one frame, mostly on Snowdream.
- **Free space for saves** is read from the drive that holds them.
- **Memory set-up at start-up** is more robust, which removes a cause of rare crashes on some PCs.
- **Error handling**: a stack overflow is now reported instead of closing the game without a message.
- Four known issues listed for 0.1.0 are fixed: the rare crash while a race loads, the stretched race HUD on 21:9 / 32:9, the flash when your rider respawns, and the missing VSync option.

### New
- **Launcher, `OpenTricky.exe`**, separate from the game; `SSX Tricky.exe` starts the game straight away with your settings.
  - Home page themed after one of the game's tracks, picked at random at each start, with a *What's new* panel and links to the release notes, GitHub and Ko-fi.
  - Disc image check: clear messages when the disc image is missing, moved or not the right one; PLAY stays greyed out until it is (`.iso` or `.xiso`).
  - Settings in six tabs (*Display*, *Graphics*, *Audio*, *Controls*, *Game*, *Advanced*), with presets: *Original Xbox* (every PC extra off), *Recommended* and *Steam Deck* (1280×800, 60 FPS, no soft shadows, no HD textures).
  - Full keyboard and controller remapping, with a warning for keys already in use. The launcher works with keyboard, mouse or controller.
  - **Updates**: at start, the launcher asks GitHub whether a newer version is out and offers to install it (*Check for updates*: *Ask before installing*, the default, or *Never*: no request at all; *Update channel*: *Stable* or *Unstable*). The download is checked against the release's `SHA256SUMS.txt`, nothing is changed if it can't be, and the previous version is kept for *Restore* (*Settings → Advanced*). Saves, settings and your disc image are never touched.
  - *Skip launcher next time*: the game starts straight away; hold Shift (or Select on a controller) at start to see the launcher again.
  - The launcher hides while you play. If the game closes on an error, it says so and can *Prepare a bug report* (a zip on your Desktop; nothing is sent). *Open logs* opens the log folder.
  - *About OpenTricky*, with the version, the credits and the licences.
- ***Button style*** (*Controls* tab): *Auto* (Xbox modern for now), *Xbox modern*, *PlayStation modern* and *PS2 original* (the PS2 look: pixel buttons at their original size, and the PS2 layout of the trick text). The buttons in the tricks panel, trick book, replay help and menus follow it.
- **Controller pictures in each style**: the trick tutorial and *Configure Controller* show the PS2 controller, a DualShock 4-style or an Xbox One-style controller, with the PS2 labels in every style.
- ***Speakers*** (*Audio* tab): *Auto*, *Stereo* or *5.1*. The game's six-speaker mix reaches 5.1 speakers: voices in the centre, the rear speakers during races. Stereo is unchanged. Not yet tested on real 5.1 speakers: reports are welcome.
- ***VSync***: On (default), *Adaptive* (a late frame shows at once) or *Off*. The frame rate limit now defaults to your screen's refresh rate, detected automatically.
- ***Menus*** (*Display* tab): *Original 4:3* (default), the menus exactly as the Xbox drew them, centred with black bars; or *Xbox 16:9*, the game's own widescreen menus, in a centred 16:9 frame on wider screens. Races use the whole width with both.
- ***Race HUD size***: 100, 90, 85 (default), 80 or 70 %, or *Like the Xbox* (stretched).
- **Save backup**: before a save is overwritten, the game keeps a copy of the previous one in a `UDATA-backup` folder next to your saves (*Save backup copy*, on by default).
- **Crash and freeze reports**: if the game stops on an error or shows nothing new for 30 seconds, it saves a report in a `CrashReports` folder (end of the log, settings, a small crash dump; user name and folders removed). Nothing is sent.
- **Optional HD textures** (off by default): point the launcher to your own copy of the HD textures by Bl4ckH4nd (not included).

### Better
- **PS2 controls everywhere**: all 15 grabs on the shoulder buttons and triggers (LB / RB / LT / RT = L1 / R1 / L2 / R2), and the launcher's *Controls* tab names each button the PlayStation way.
- **Played like the PS2 game**: Boost and Tweak on Square only (Circle does nothing); spins and flips on the D-pad in the *Default* preset (in the air, the left stick leans the rider); L3 cancels a jump (keyboard: X); Triangle is the reverse camera in the *Pro* preset, shown as "combat cam" in *Configure Controller*.
- **PS2 lessons and help**: the trick book lessons and the trick text follow the PS2 layout (PS2 shoulder order, Tweak shown as Square alone); the loading-screen controller picture describes the PS2 actions; the Xbox *Basic Controls* screen after the first logo video is skipped.
- **Modern button styles**: LB / RB (L1 / R1) as tall and as sharp as the triggers, with matching letters; each button centred where the original one was; sticks shown in the replay help; in the menus, the face buttons sit level with their text.
- **Race HUD**: keeps its proportions on every screen shape, 16:9 included, instead of being stretched; each part sits at its own edge or in the centre.
- **Wide screens**: the start-up videos keep their 4:3 shape with black bars; the 2D shown during a race outside the HUD (finish banner and time, pause, Top 5, results) keeps its proportions; menu panels stretch their dark background and gold bars to the edges while their text and icons keep their shape.
- ***No stretch* field of view**: on screens wider than 16:9, the chase camera sits further back so your rider keeps its 16:9 size and place.
- **Faster**: the game waits less for the renderer, and the renderer sends each draw to the graphics card in a single upload. The busiest moments of Garibaldi, Snowdream and Elysium gain the most; light scenes gain little.
- **Smoother high frame rates**: interpolated frames are timed on the game's own ticks, so riders and the camera jump much less during a hitch.
- **Draw distance *Far* / *Max***: mist banks follow the longer draw distance instead of popping in close to you. *Original* is unchanged.
- **PC texts**: the save and controller messages are reworded for a PC (save folder, free disk space; no more *Xbox*, *hard disk* or *Press A*). When there is not enough room to save, *Exit to dashboard* reads *Quit game* and closes the game. The empty memory unit lines are gone from the Save / Load screens.
- **Faster start-up**: the save check messages no longer stay on screen longer than the check; the first logo video comes up to about 4 seconds sooner.
- **New defaults**: borderless fullscreen at your screen's size, *Auto* screen shape (your screen's own shape), *Smooth edges* on *High*, *Soft shadows* on, *Log file* on.
- Both programs show their version in Windows file properties, and the log starts with the version and the settings file used.

### Removed
- The *Control scheme* setting and the Xbox layout: the PS2 layout is the only one.
- *Button icons*, replaced by *Button style*.
- The MSAA setting.
- The launcher window inside `SSX Tricky.exe`, and its menu sounds: the launcher is now `OpenTricky.exe`.
- The old `SSX Tricky.ini`: settings are now in `settings.ini` next to `OpenTricky.exe` (or in `Documents\My Games\SSX Tricky\` if that folder can't be written). Choose your disc image and settings again; saves are not touched.
- The launcher's button to open the screenshots and saves folders (`F12` still saves to `Screenshots`; *Open logs* opens the log folder).
- *Texture sharpness* is now called *Texture filtering*.

### Known issues
- At the start of a race, the picture can briefly look doubled or shifted with some settings. We're looking into it: tell us your settings.
- During the opening logo video, the first press of Start (Enter on the keyboard) is sometimes ignored: press it again. Very rarely it ignores more presses: let the video play to the end, or restart the game.
- **Performance**: frame rate drops when riders collide; Snowdream runs slower than other tracks.
- **Above 60 FPS, the controls answer one game step later** (about 17 ms). Set *Frame rate limit* to *60* for the Xbox's exact timing.
- Only Xbox-style (XInput) controllers are supported natively, so *Button style: Auto* shows Xbox buttons.
- With the PlayStation button styles, the replay help still calls the Select button *BACK*.
- **Steam Deck and Linux** (Proton): not tested yet, the *Steam Deck* preset included.
- **5.1 surround** is not yet tested on real 5.1 speakers.
- **Terrain**: some pieces of terrain show visible seams. Probably the original game too; we're checking.

See also [Known issues](README.md#known-issues) in the README.

## [0.1.0-unstable] — 2026-10-04

First public release of OpenTricky.

### Closer to the Xbox
- Fog and mist banks over the courses are drawn again. Their faces were being culled the wrong way round.
- The sun's lens flares are back. The GPU's visibility tests (occlusion queries) are now emulated.
- Board tops are no longer black, including the Uberboard on the Board screen. The terrain's distance haze is back as well.
- The Xbox's gamma ramp is applied, so colours and brightness match the console. Before, the picture was about 12 % too bright.
- The race fly-over and the rider intros play in full instead of being skipped.
- Fixed a rare freeze at the first logo video on start-up (the audio chip's interrupt is now emulated).
- Fixed the sound crackling: the emulated audio chip now runs in step with the game's mixer.

### Performance
- New frame rate limits: 120, 144, 240 and Unlimited, in addition to 60.
  The game logic stays at 60 steps per second. The camera and riders are interpolated in between and restored exactly afterwards, so the gameplay doesn't change.
- A lighter renderer: graphics state is cached, so there are about 4× fewer Direct3D calls per frame. The renderer no longer stalls waiting on the game.
- Particles (snow spray and trails) are drawn on the GPU, which removes the CPU spikes.
- Shorter audio delay: 8 buffers by default instead of 16, without underruns.

### Display
- Ultrawide 21:9 and 32:9, plus Auto (your monitor's shape). The game draws a wider view itself, so nothing is stretched.
  The *Field of view* setting offers No stretch, Balanced and Full.
- *Smooth edges* (SMAA, Low to Ultra). Menu and HUD text are drawn after the smoothing, so they stay sharp.
- *Soft shadows* (optional): shadow edges fade over a few pixels.
- *Draw distance* (optional): Original, Far (×1.5) or Max (×2), with a safe limit per track.

### PC side
- A new launcher in the game's style: track-card background, a random rider, settings in tabs, and menu sounds.
  It has a fade when you press PLAY.
- Keyboard and controller remapping in the launcher.
- A clean borderless game window without a menu bar: `Alt+Enter` / `F11` for fullscreen, `F12` for a screenshot, `Alt+F4` to quit.
- `F12` screenshots work on every PC now. A built-in PNG writer is used when Windows' encoder is missing.
- Saves go to `Documents\My Games\SSX Tricky\Saves`. A `portable.txt` file keeps them next to the game, and you can also choose your own folder.
  Saves from older versions are found and kept.
- Every fix and extra is a setting in the launcher (section `[Fork]` of `SSX Tricky.ini`).

### Building
- One command builds everything from your disc image: `build.bat "<your .iso>"`. No other extraction tool is needed.

### Known issues
See [Known issues](README.md#known-issues) in the README.
