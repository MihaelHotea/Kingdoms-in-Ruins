# Kingdoms in Ruins

A turn-based strategy game for 2 players over TCP. Two rival kingdoms fight for an island: they gather resources, expand their land, build, and attack.

- **Server:** Python 3 (`server/server.py`) on Windows, one thread per client (based on the lab template).
- **Client:** C with a GTK window (`client/client.c`) on Ubuntu.
A turn-based strategy game for 2 players over TCP. Two rival kingdoms fight for an island: they gather resources, expand their land, build, and attack.

![Kingdoms in Ruins Gameplay](<assets/Screenshot From 2026-12-03 17-52-26.png>)
## How to run: server on Windows, clients on Ubuntu

**1. Windows: start the server** (PowerShell or cmd), or double-click `server\start_server.bat`
```
cd "D:\Facultate\Anul 2\Computer networks\proiect\kingdoms-in-ruins\server"
py server.py
```
Use `py`, not `python`. On this laptop, `python` opens a broken Microsoft Store shortcut.

Keep the server's terminal open and watch it. It shows the whole game as it happens:
![Feedback in Terminal](<assets/Screenshot 2026-12-03 181918.png>)

```
===== Round 1 of 10: Alice's turn (Blue) =====
Alice's turn (round 1). Income: +3 gold, +2 wood, +6 food, the army ate 3 food.
   Now playing: Alice (3 orders, 40 seconds).   Castles: Alice 12/12, Bob 12/12.   Score: 10 - 10
Alice's soldier took D4.
Alice recruited a soldier at C2.
   Alice has 2 orders left.
[chat] Alice: good luck Bob
Alice ended the turn.

===== Round 1 of 10: Bob's turn (Red) =====
...
Alice's catapult hit Bob's castle at M9 for 6.
Bob's castle has fallen! The whole kingdom of Bob is destroyed.
Alice takes all 21 provinces of Bob.

===== GAME OVER: Alice wins (destroyed Bob's castle and the whole kingdom fell) =====
```
Stop the server with **Ctrl+C**.

**2. Ubuntu: compile the client** (GTK must be installed: `sudo apt install libgtk-3-dev pkg-config`)
```
cd "/mnt/d/Facultate/Anul 2/Computer networks/proiect/kingdoms-in-ruins/client"
gcc client.c -o client $(pkg-config --cflags --libs gtk+-3.0)
```

**3. Ubuntu: one terminal per player**

Terminal 2:
```
./client Alice
```
Terminal 3 (`cd` into the same folder first):
```
./client Bob
```
![The lobby](<assets/Screenshot From 2026-12-03 17-45-33.png>)
Each command opens a game window and **keeps running in its terminal**, which shows everything that happens: the connection, turns, battles, chat and the winner. Stop it with **Ctrl+C** in the terminal, or by closing the window. Either way the client tells the server it is leaving. The first player to connect is **Blue** and plays first. The second is **Red**.

With the "Server IP" box empty, the client first tries `127.0.0.1`. If no server answers there, it asks the network with a UDP broadcast, which finds the Windows server from WSL. You can also type the IP, or run `./client Alice 172.18.48.1`. When a game ends, the server opens a new lobby: press **Play again** in both windows.

## Clients in a VirtualBox Ubuntu machine

The folder `virtualbox-client/` puts the client into the VirtualBox machine **UBUNTU**, through a CD image: the machine needs no shared folder, clipboard or Guest Additions.

1. On Windows, `virtualbox-client/build_iso.ps1` makes `KingdomsInRuins-Ubuntu.iso` (with `client.c`, `install.sh`, `CITESTE-MA.txt` and `client-prebuilt`) and puts it in the machine's CD drive:
   ```
   powershell -ExecutionPolicy Bypass -File build_iso.ps1
   ```
2. Start the server on Windows (`py server.py`) and the machine in VirtualBox.
3. In Ubuntu, open a terminal and run once:
   ```
   bash /media/$USER/KINGDOMS/install.sh
   ```
   It copies the files to `~/kingdoms-in-ruins`, installs gcc and GTK 3 if they are missing, and compiles `client.c`. Ubuntu 25.04 is no longer supported, so if apt cannot find its packages, the script offers to switch apt to `old-releases.ubuntu.com`. If compiling is impossible, it uses `client-prebuilt`: the same `client.c`, compiled in WSL Ubuntu 24.04.
4. One terminal per player: `cd ~/kingdoms-in-ruins`, then `./client Alice` and `./client Bob`.

The machine's network is **Bridged** (Wi-Fi), so the client finds the server with the UDP broadcast. If it doesn't, type the IP that the server's terminal shows (`./client Alice 10.114.192.105`), or switch the machine to **NAT**, where the default gateway (10.0.2.2) is the Windows computer.

## The quick way (Windows, two laptops)

- **Host:** double-click **`Porneste jocul.bat`**. It opens the server in its own window and your game window. Type your name and press **Connect**.
- **The other player:** unzip `windows-client/KingdomsInRuins-Windows.zip` (nothing to install), double-click **`Joaca Kingdoms in Ruins.bat`**, type a name and press **Connect**.

With the "Server IP" box empty, the client finds the server by itself on the local network (see *Finding the server* below). If the network blocks that, the server window shows the IP to type in. `CITESTE-MA.txt` inside the zip explains this in Romanian.

The Windows build comes from the same `client/client.c`: only the socket part has a few `#ifdef _WIN32` lines (Winsock, and a GLib socket watch instead of `g_unix_fd_add`). To rebuild it after changing the code, run `bash windows-client/build_windows.sh` in an MSYS2 UCRT64 shell. It needs `pacman -S mingw-w64-ucrt-x86_64-gtk3 mingw-w64-ucrt-x86_64-pkgconf`.

## How to play

**Total destruction.** Destroy the enemy castle and the whole enemy kingdom falls with it: all its units and buildings are destroyed and all its land becomes yours. Each kingdom starts with an army, units march fast, and **every unit can move and attack in every turn**, so the armies meet by round 2 or 3 and a castle usually falls around round 7. On your turn you also get **3 orders** and at most **40 seconds**. Each card in the panel shows the health of that kingdom's castle.

**Forward »** jumps to the end. The computer plays both kingdoms quickly, one move every 0.15 s, so you watch the rest of the game in a few seconds, until somebody wins. Either player can press it. A clock in the panel counts down and turns red in the last 10 seconds, and when it runs out the server passes the turn on by itself.

| What | How | Costs |
|---|---|---|
| **Move** | Click one of your shields (units), then a bright province. Each unit can move once per turn. | free |
| **Attack** | Click one of your shields, then a red province: an enemy unit or building in range. Each unit can attack once per turn, before or after moving. | free |
| **Recruit** | Click a unit button, then a gold province next to your castle or a barracks. New units can act from your next turn. | 1 order |
| **Build** | Click a building button, then a gold province of your land. | 1 order |
| **Claim land** | Click **Claim land**, then a free province touching your kingdom (costs 2 food). | 1 order |

Press **End turn** to give the turn to the other player. The other player watches every action live. Right click cancels what you are doing.

## Rules

**Start.** Each kingdom starts with a castle, an army of 2 soldiers and 1 archer that can march on turn 1, and 12 gold, 12 wood and 12 food.

**The island.** A 14×10 map. Plains give 1 food per turn, forests 1 wood, hills 1 gold, and the 4 **ancient ruins** in the middle 2 gold. Water and mountains can't be crossed. Walking into a forest costs 2 moves, and a unit standing in a forest takes 1 less damage.

**Your turn starts with:**
1. Your towers and your castle each shoot the weakest enemy unit within 2 tiles, for 2 damage.
2. Income from every tile you own and from your buildings. Your castle gives +3 gold, +2 wood, +3 food.
3. Every unit eats 1 food. If there isn't enough food, every unit loses 2 health.

**Units** (stats are sent by the server, so the client always shows the real numbers):

| Unit | Cost | Health | Attack | Range | Moves | Notes |
|---|---|---|---|---|---|---|
| Soldier | 3 gold, 2 food | 10 | 4 | 1 | 4 | cheap and solid |
| Archer | 2 gold, 3 wood, 2 food | 7 | 3 | 2 | 4 | hits from 2 tiles |
| Knight | 5 gold, 1 wood, 3 food | 14 | 5 | 1 | 5 | fast and strong |
| Catapult | 4 gold, 5 wood, 2 food | 8 | 2 | 3 | 3 | triple damage to buildings |

**Combat.** The attacker deals its attack in damage. If the defender survives and can reach the attacker, it hits back for half its attack. Units at 0 health are removed.

**Buildings:**

| Building | Cost | Health | Where | Effect |
|---|---|---|---|---|
| Farm | 3 wood | 6 | plains | +2 food per turn |
| Mine | 1 gold, 3 wood | 6 | hills | +3 gold per turn |
| Tower | 4 gold, 4 wood | 12 | plains, forest, hills | shoots one enemy within 2 tiles every turn |
| Barracks | 3 gold, 5 wood | 10 | plains, forest, hills | recruit next to it |
| Castle | (start) | 12 | | +3 gold, +2 wood, +3 food, shoots like a tower |

Units can't walk onto enemy buildings: destroy them first. A unit that walks onto enemy or free land takes it for its kingdom.

**Winning.**
1. **Total destruction:** destroy the enemy **castle** (12 health). The whole enemy kingdom falls: every enemy unit and building is destroyed and all enemy provinces become yours.
2. Hold **all 4 ruins** at the start of your turn.
3. If nobody has won after **10 rounds**, the higher score wins. Score = provinces + 3 per building + 2 per unit + 5 per ruin + **glory**. Glory is +3 for every enemy unit you defeat (in an attack, a counterattack or with a tower) and +5 for every enemy building you destroy.

To make games longer or shorter, change `TURN_SECONDS`, `MAX_ROUNDS`, the castle's health in `BUILDINGS` or `ACTIONS` (orders per turn) at the top of `server/server.py`. The clients get the numbers from the server. `SCORE_TO_WIN` brings back the old race to a target score (0 turns it off).

**Balance.** The numbers were tuned by letting the computer play hundreds of games against itself: 85 of 100 games end by total destruction, on average in round 7, and both colours win about equally often.

**Forward.** When a client sends `FORWARD`, the server sets `forward = True`, refuses player actions from then on, and starts a thread that runs a simple computer player (`ai_step`). That player does one move at a time, with the same checks as a human move: attack (the castle first, then the weakest unit), march (towards ruins and enemies at first; once it has 4 units, or from round 4, every unit marches on the enemy castle, except units near home when enemies come close to its own castle), then use its orders to recruit, build a mine or farm, or claim land. When it has nothing useful left, it ends the turn. The thread takes the lock for each move and sleeps between moves, so both windows show the game playing itself. A little randomness makes the end different each time.

**The turn clock.** When a turn starts, the server starts a `threading.Timer` for 40 seconds. If the player ends the turn first, the old timer finds that the turn has changed and does nothing. Otherwise it takes the lock and passes the turn on. Each `TURN` message carries the seconds left, so both windows show the same countdown.

If a player leaves, the other one wins. All the numbers are constants at the top of `server/server.py`.

## How the program works

```
 ./client (Ubuntu)                  server.py (Windows)                ./client (Ubuntu)
 ┌──────────────┐  TCP :7777   ┌───────────────────────┐  TCP :7777   ┌──────────────┐
 │ GTK window   │─── MOVE ────►│ main: accept()        │◄── END ──────│ GTK window   │
 │ + socket     │◄── UNITS ────│ thread f(cs,1)        │─── TURN ────►│ + socket     │
 │ watch        │◄── FX, LOG ──│ thread f(cs,2)        │─── UNITS ───►│ watch        │
 └──────────────┘              │ shared Game + Lock    │              └──────────────┘
                               └───────────────────────┘
```

**Server.** Like the lab template, the main loop calls `accept()` and starts a `Thread(target=f, args=(cs, i))` for every client. Each thread reads lines from its client and handles them while holding a `Lock`, because both threads share the same `Game`. The server is the referee: it checks every action (whose turn it is, orders left, range, cost, terrain), applies it, and sends the new state to **both** clients. That's why the other player sees every move live.

**Client.** The client follows the template's `socket()` → `connect()` → `send()` → `recv()` → `close()` steps. GTK runs its own event loop for clicks and drawing. `g_unix_fd_add()` asks that loop to call `OnSocket()` whenever the server sends data, so `recv()` never freezes the window. `connect()` has a 5-second limit. The client gets the rules (unit and building stats) from the server at the start, so it never disagrees with it. It only uses them to highlight what you can do.

**How the map is drawn.** For the game the island is a 14×10 grid, but the client paints it like an old fantasy map:
- **Wobbly provinces.** Before looking up which tile a pixel belongs to, every pixel is pushed a little in a smooth random direction (value noise). That bends the straight grid lines into wobbly province borders. The push is always less than half a tile, so every tile keeps its centre, and mouse clicks use the same lookup, so they hit the province you see.
- **Three cached picture layers**, so the window never redraws more than it needs to:
  1. Land and sea, painted pixel by pixel once when the map arrives. The sea gets darker with the distance from the coast (a distance transform) and has contour lines, and the land has a dark coastline, thin province borders, and drawn trees, hills, mountains and ruins.
  2. The kingdoms: a light wash of their colour with a thick border. It is rebuilt only when land changes owner.
  3. Highlights for the selected unit or action, rebuilt only when they change.
- **Drawn on top every frame:** castles as banners (Blue: a star, Red: a crown), units as heraldic shields (sword, bow, helmet, catapult), buildings as parchment medallions, and the animations.

**Finding the server.** If the "Server IP" box is empty, the client tries, in order:
1. `127.0.0.1`: the server is on this computer.
2. A **UDP broadcast**: it sends `KINGDOMS?` to UDP port 7778 on every network the computer is on, to 255.255.255.255 and to the broadcast address of each network card. A thread in the server listens on UDP 7778 and answers `KINGDOMS! 7777`, and the address that answer comes from is the server. The client waits 1.5 s for it. This finds the Windows server from WSL, from a VirtualBox machine in Bridged mode, and from another laptop on the same Wi-Fi.
3. The default gateway (Ubuntu only): in a VirtualBox machine using NAT, that is the Windows computer running it (VirtualBox's NAT does not pass broadcasts on to Windows).

The game itself still uses TCP. UDP is only used for this one question and answer.

**Message boundaries.** TCP is a byte stream: one `recv()` can return half a message or several at once. Every message ends with `\n`, and both sides keep a buffer that they cut at each newline.

## Protocol

All messages are text lines ending in `\n`. Coordinates are `x y` from the top-left corner, starting at 0.

**Client → server**

| Message | Meaning |
|---|---|
| `JOIN <name>` | Join the lobby (the game starts when 2 players joined) |
| `MOVE <ux> <uy> <tx> <ty>` | Move the unit on (ux,uy) to (tx,ty) |
| `ATTACK <ux> <uy> <tx> <ty>` | The unit on (ux,uy) attacks the unit or building on (tx,ty) |
| `RECRUIT <unit> <x> <y>` | Recruit `soldier`, `archer`, `knight` or `catapult` on (x,y) |
| `BUILD <building> <x> <y>` | Build `farm`, `mine`, `tower` or `barracks` on (x,y) |
| `CLAIM <x> <y>` | Claim a free tile |
| `END` | End your turn |
| `FORWARD` | Let the computer play both kingdoms to the end of the game |
| `CHAT <text>` | Message to the other player |
| `QUIT` | Leave |

**Server → client**

| Message | Meaning |
|---|---|
| `WELCOME <id>` | Your player number: 0 (Blue, plays first) or 1 (Red) |
| `PLAYERS <n> <name0> <name1>` | Who is in the lobby |
| `LOBBY <joined> 2` | Lobby progress |
| `START <w> <h> <rounds> <orders> <ruins> <score> <seconds>` | The game begins: map size, round limit, orders per turn, ruins needed to win, score needed to win (0 = no score race), seconds per turn |
| `MAP <row1> <row2> ...` | Terrain: `~` water, `.` plains, `F` forest, `H` hills, `^` mountain, `R` ruins, `C` castle |
| `UNITTYPE <name> <gold> <wood> <food> <hp> <attack> <range> <move>` | Stats of a unit type |
| `BUILDTYPE <name> <gold> <wood> <food> <hp> <terrain> <+gold> <+wood> <+food>` | Stats of a building type |
| `CLAIMCOST <food>` | Cost of claiming a tile |
| `RES <id> <gold> <wood> <food> <score> <ruins>` | A player's resources and score (one line per player) |
| `OWN <w*h characters>` | Owner of every tile, row by row: `0`, `1` or `.` (nobody) |
| `BUILDINGS <type:x:y:owner:hp> ...` | All buildings |
| `UNITS <type:x:y:owner:hp:canMove:canAttack> ...` | All units |
| `TURN <id> <round> <ordersLeft> <secondsLeft>` | Whose turn it is, and how long it has left |
| `FX <kind> <x> <y> [text]` | Play an animation: `HIT`, `SHOT`, `DEATH`, `BOOM`, `BUILD`, `RECRUIT`, `CLAIM` |
| `FORWARD` | Someone pressed Forward: the computer now plays both kingdoms to the end |
| `LOG <text>` | What happened, for the message box |
| `CHAT <id> <text>` | A chat message |
| `ERROR <text>` | Your action was refused, and why |
| `GAMEOVER <winnerId> <reason>` | The game ended (`-1` = nobody won) |

After every accepted action the server sends the whole state again (`RES`, `OWN`, `BUILDINGS`, `UNITS`, `TURN`). It's small, and the clients can never get out of sync.

## Files

```
Porneste jocul.bat               one click: server + your game window (Windows)
server/server.py                 game server (Python 3)
server/start_server.bat          starts only the server on Windows (uses "py")
client/client.c                  game client (GTK window), for Ubuntu and Windows
windows-client/build_windows.sh  builds the Windows version (MSYS2 UCRT64 shell)
windows-client/KingdomsInRuins-Windows.zip   the Windows version, ready to give to someone
virtualbox-client/build_iso.ps1  makes the CD image for the VirtualBox machine and puts it in its CD drive
virtualbox-client/install.sh     runs inside the VirtualBox Ubuntu: copies, installs GTK, compiles
virtualbox-client/KingdomsInRuins-Ubuntu.iso  the CD image
```
