import time
import socket
import random
from threading import Thread, Lock, Timer

PORT = 7777
ACTIONS = 3
SCORE_TO_WIN = 0
TURN_SECONDS = 40
MAX_ROUNDS = 10
RUINS_TO_WIN = 4
ORDER_ACTIONS = ("RECRUIT", "BUILD", "CLAIM")
START_RES = {"gold": 12, "wood": 12, "food": 12}
CLAIM_FOOD = 2
TOWER_DAMAGE = 2
TOWER_RANGE = 2
STARVE_DAMAGE = 2
FORWARD_DELAY = 0.15
RES = ["gold", "wood", "food"]

MAP = [
    "~~~~~~~~~~~~~~",
    "~C..FF.H..F..~",
    "~..F..^..H.F.~",
    "~.H...^.R...F~",
    "~F..R....^...~",
    "~...^....R..F~",
    "~F...R.^...H.~",
    "~.F.H..^..F..~",
    "~..F..H.FF..C~",
    "~~~~~~~~~~~~~~",
]
W, H = len(MAP[0]), len(MAP)
CASTLES = [(1, 1), (W - 2, H - 2)]
START_ARMY = [[("soldier", 2, 1), ("soldier", 1, 2), ("archer", 2, 2)],
              [("soldier", W - 3, H - 2), ("soldier", W - 2, H - 3), ("archer", W - 3, H - 3)]]
GLORY_KILL = 3
GLORY_BUILDING = 5

TILE_INCOME = {".": {"food": 1}, "F": {"wood": 1}, "H": {"gold": 1}, "R": {"gold": 2}, "C": {}}

UNITS = {
    "soldier":  ({"gold": 3, "wood": 0, "food": 2},  10,  4,     1,    4),
    "archer":   ({"gold": 2, "wood": 3, "food": 2},   7,  3,     2,    4),
    "knight":   ({"gold": 5, "wood": 1, "food": 3},  14,  5,     1,    5),
    "catapult": ({"gold": 4, "wood": 5, "food": 2},   8,  2,     3,    3),
}
BUILDINGS = {
    "farm":     ({"gold": 0, "wood": 3, "food": 0},   6,  ".",        {"food": 2}),
    "mine":     ({"gold": 1, "wood": 3, "food": 0},   6,  "H",        {"gold": 3}),
    "tower":    ({"gold": 4, "wood": 4, "food": 0},  12,  ".FH",      {}),
    "barracks": ({"gold": 3, "wood": 5, "food": 0},  10,  ".FH",      {}),
    "castle":   ({"gold": 0, "wood": 0, "food": 0},  12,  "C",        {"gold": 3, "wood": 2, "food": 3}),
}
SIEGE_BONUS = 3
NEUTRAL = -1

lock = Lock()


class Unit:
    def __init__(self, kind, x, y, owner):
        self.kind, self.x, self.y, self.owner = kind, x, y, owner
        self.hp = UNITS[kind][1]
        self.moved = True
        self.attacked = True


class Building:
    def __init__(self, kind, x, y, owner):
        self.kind, self.x, self.y, self.owner = kind, x, y, owner
        self.hp = BUILDINGS[kind][1]


class Player:
    def __init__(self, cs, name):
        self.cs = cs
        self.name = name
        self.id = -1
        self.left = False
        self.res = dict(START_RES)
        self.glory = 0


class Game:
    def __init__(self):
        self.state = "lobby"
        self.players = []
        self.turn_of = 0
        self.round = 0
        self.actions = 0
        self.turn_serial = 0
        self.deadline = 0.0
        self.forward = False
        self.owner = [[NEUTRAL] * W for _ in range(H)]
        self.units = []
        self.buildings = {}


game = Game()


def log(text):
    print(time.strftime("%H:%M:%S") + "  " + text)


def send(p, text):
    if p.left:
        return
    try:
        p.cs.sendall((text + "\n").encode("utf-8"))
    except OSError:
        pass


def broadcast(text):
    for p in game.players:
        send(p, text)
    if text.startswith("LOG "):
        log(text[4:])


def inside(x, y):
    return 0 <= x < W and 0 <= y < H


def land(x, y):
    return inside(x, y) and MAP[y][x] not in "~^"


def cell_name(x, y):
    return chr(ord("A") + x) + str(y + 1)


def unit_at(x, y):
    for u in game.units:
        if u.x == x and u.y == y:
            return u
    return None


def distance(ax, ay, bx, by):
    return abs(ax - bx) + abs(ay - by)


def afford(p, cost):
    return all(p.res[r] >= cost.get(r, 0) for r in RES)


def pay(p, cost):
    for r in RES:
        p.res[r] -= cost.get(r, 0)


def cost_text(cost):
    return ", ".join("%d %s" % (cost[r], r) for r in RES if cost.get(r))


def ruins_of(pid):
    return sum(1 for y in range(H) for x in range(W) if MAP[y][x] == "R" and game.owner[y][x] == pid)


def castle_hp(pid):
    b = game.buildings.get(CASTLES[pid])
    return b.hp if b and b.kind == "castle" else 0


def score(pid):
    g = game
    tiles = sum(row.count(pid) for row in g.owner)
    builds = sum(1 for b in g.buildings.values() if b.owner == pid and b.kind != "castle")
    units = sum(1 for u in g.units if u.owner == pid)
    return tiles + 3 * builds + 2 * units + 5 * ruins_of(pid) + g.players[pid].glory


def walkable(x, y, owner):
    if not land(x, y) or unit_at(x, y):
        return False
    b = game.buildings.get((x, y))
    return b is None or (b.kind != "castle" and b.owner == owner)


def reachable(u):
    move = UNITS[u.kind][4]
    best = {(u.x, u.y): 0}
    todo = [(u.x, u.y)]
    while todo:
        x, y = todo.pop(0)
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if not walkable(nx, ny, u.owner):
                continue
            cost = best[(x, y)] + (2 if MAP[ny][nx] == "F" else 1)
            if cost <= move and cost < best.get((nx, ny), 99):
                best[(nx, ny)] = cost
                todo.append((nx, ny))
    del best[(u.x, u.y)]
    return set(best)


def kill_unit(u, how, killer=None):
    game.units.remove(u)
    broadcast("FX DEATH %d %d" % (u.x, u.y))
    glory = ""
    if killer is not None and killer != u.owner:
        game.players[killer].glory += GLORY_KILL
        glory = " +%d glory for %s" % (GLORY_KILL, game.players[killer].name)
    broadcast("LOG %s's %s at %s %s.%s" % (game.players[u.owner].name, u.kind, cell_name(u.x, u.y), how, glory))


def state_lines():
    g = game
    lines = []
    for p in g.players:
        lines.append("RES %d %d %d %d %d %d" % (p.id, p.res["gold"], p.res["wood"], p.res["food"],
                                                score(p.id), ruins_of(p.id)))
    lines.append("OWN " + "".join("." if o < 0 else str(o) for row in g.owner for o in row))
    lines.append("BUILDINGS" + "".join(" %s:%d:%d:%d:%d" % (b.kind, b.x, b.y, b.owner, b.hp)
                                       for b in g.buildings.values()))
    lines.append("UNITS" + "".join(" %s:%d:%d:%d:%d:%d:%d" % (u.kind, u.x, u.y, u.owner, u.hp,
                                                             0 if u.moved else 1, 0 if u.attacked else 1)
                                   for u in g.units))
    lines.append("TURN %d %d %d %d" % (g.turn_of, g.round, g.actions,
                                       max(0, int(g.deadline - time.time() + 0.5))))
    return lines


def send_state():
    for line in state_lines():
        broadcast(line)


def send_lobby():
    for idx, p in enumerate(game.players):
        p.id = idx
        send(p, "WELCOME %d" % idx)
    broadcast("PLAYERS %d %s" % (len(game.players), " ".join(p.name for p in game.players)))
    broadcast("LOBBY %d 2" % len(game.players))


def start_game():
    g = game
    g.state = "playing"
    broadcast("START %d %d %d %d %d %d %d" % (W, H, MAX_ROUNDS, ACTIONS, RUINS_TO_WIN, SCORE_TO_WIN, TURN_SECONDS))
    broadcast("MAP " + " ".join(MAP))
    for name, (cost, hp, atk, rng, move) in UNITS.items():
        broadcast("UNITTYPE %s %d %d %d %d %d %d %d" % (name, cost["gold"], cost["wood"], cost["food"],
                                                         hp, atk, rng, move))
    for name, (cost, hp, terrain, income) in BUILDINGS.items():
        broadcast("BUILDTYPE %s %d %d %d %d %s %d %d %d" % (name, cost["gold"], cost["wood"], cost["food"], hp,
                                                             terrain, income.get("gold", 0),
                                                             income.get("wood", 0), income.get("food", 0)))
    broadcast("CLAIMCOST %d" % CLAIM_FOOD)
    for pid, (cx, cy) in enumerate(CASTLES):
        g.buildings[(cx, cy)] = Building("castle", cx, cy, pid)
        for y in range(cy - 1, cy + 2):
            for x in range(cx - 1, cx + 2):
                if land(x, y):
                    g.owner[y][x] = pid
        for kind, ux, uy in START_ARMY[pid]:
            u = Unit(kind, ux, uy, pid)
            u.moved = u.attacked = False
            g.units.append(u)
    broadcast("LOG The battle for the island begins! %s (Blue) plays first, %s (Red) second."
              % (g.players[0].name, g.players[1].name))
    broadcast("LOG Destroy the enemy castle and the whole kingdom falls with it. "
              "You also win by holding all %d ruins, or with the best score after %d rounds. "
              "Every unit can move and attack each turn; you also get %d orders for recruiting, "
              "building and claiming land. A turn lasts at most %d seconds."
              % (RUINS_TO_WIN, MAX_ROUNDS, ACTIONS, TURN_SECONDS))
    start_turn(0)


def start_turn(pid):
    g = game
    g.turn_of = pid
    if SCORE_TO_WIN > 0 and pid == 0 and g.round >= 1:
        s0, s1 = score(0), score(1)
        if max(s0, s1) >= SCORE_TO_WIN and s0 != s1:
            w = 0 if s0 > s1 else 1
            game_over(g.players[w], "reached %d points with the best score (%d to %d)"
                      % (SCORE_TO_WIN, max(s0, s1), min(s0, s1)))
            return
    if pid == 0:
        g.round += 1
    if g.round > MAX_ROUNDS:
        s0, s1 = score(0), score(1)
        if s0 == s1:
            game_over(None, "%d rounds are over and the scores are equal (%d)" % (MAX_ROUNDS, s0))
        else:
            w = 0 if s0 > s1 else 1
            game_over(g.players[w], "best score after %d rounds (%d to %d)" % (MAX_ROUNDS, max(s0, s1), min(s0, s1)))
        return
    p = g.players[pid]
    print("")
    log("===== Round %d of %d: %s's turn (%s) =====" % (g.round, MAX_ROUNDS, p.name, "Blue" if pid == 0 else "Red"))

    for b in list(g.buildings.values()):
        if b.owner == pid and b.kind in ("tower", "castle"):
            targets = [u for u in g.units if u.owner != pid and distance(b.x, b.y, u.x, u.y) <= TOWER_RANGE]
            if targets:
                t = min(targets, key=lambda u: u.hp)
                t.hp -= TOWER_DAMAGE
                broadcast("FX SHOT %d %d -%d" % (t.x, t.y, TOWER_DAMAGE))
                if t.hp <= 0:
                    kill_unit(t, "was shot down by a %s" % b.kind, pid)

    gain = {r: 0 for r in RES}
    for y in range(H):
        for x in range(W):
            if g.owner[y][x] == pid:
                for r, n in TILE_INCOME.get(MAP[y][x], {}).items():
                    gain[r] += n
    for b in g.buildings.values():
        if b.owner == pid:
            for r, n in BUILDINGS[b.kind][3].items():
                gain[r] += n
    for r in RES:
        p.res[r] += gain[r]

    mine = [u for u in g.units if u.owner == pid]
    p.res["food"] -= len(mine)
    text = "%s's turn (round %d). Income: +%d gold, +%d wood, +%d food" % (
        p.name, g.round, gain["gold"], gain["wood"], gain["food"])
    if mine:
        text += ", the army ate %d food" % len(mine)
    broadcast("LOG " + text + ".")
    if p.res["food"] < 0:
        p.res["food"] = 0
        broadcast("LOG %s has no food! Every unit loses %d health." % (p.name, STARVE_DAMAGE))
        for u in mine:
            u.hp -= STARVE_DAMAGE
            if u.hp <= 0:
                kill_unit(u, "starved")

    if ruins_of(pid) >= RUINS_TO_WIN:
        game_over(p, "held %d ancient ruins" % ruins_of(pid))
        return

    for u in g.units:
        if u.owner == pid:
            u.moved = u.attacked = False
    g.actions = ACTIONS

    g.turn_serial += 1
    g.deadline = time.time() + TURN_SECONDS
    clock = Timer(TURN_SECONDS, turn_timeout, args=(g, g.turn_serial))
    clock.daemon = True
    clock.start()

    send_state()
    full = BUILDINGS["castle"][1]
    log("   Now playing: %s (%d orders, %d seconds).   Castles: %s %d/%d, %s %d/%d.   Score: %d - %d"
        % (p.name, ACTIONS, TURN_SECONDS, g.players[0].name, castle_hp(0), full,
           g.players[1].name, castle_hp(1), full, score(0), score(1)))


def turn_timeout(g, serial):
    with lock:
        if game is not g or g.state != "playing" or g.turn_serial != serial or g.forward:
            return
        p = g.players[g.turn_of]
        broadcast("LOG Time is up for %s! The turn passes on." % p.name)
        start_turn(1 - g.turn_of)


def game_over(winner, reason):
    global game
    g = game
    g.state = "over"
    send_state()
    broadcast("GAMEOVER %d %s" % (winner.id if winner else -1, reason))
    print("")
    log("===== GAME OVER: %s (%s) =====" % (winner.name + " wins" if winner else "nobody wins", reason))
    for p in g.players:
        try:
            p.cs.shutdown(socket.SHUT_WR)
        except OSError:
            pass
    game = Game()
    log("New lobby is open, waiting for 2 players")


def act_move(p, ux, uy, tx, ty):
    g = game
    u = unit_at(ux, uy)
    if not u or u.owner != p.id:
        return "There is no unit of yours on %s." % cell_name(ux, uy)
    if u.moved:
        return "That %s has already moved this turn." % u.kind
    if (tx, ty) not in reachable(u):
        return "The %s cannot reach %s this turn." % (u.kind, cell_name(tx, ty))
    u.x, u.y = tx, ty
    u.moved = True
    old = g.owner[ty][tx]
    if old != p.id:
        g.owner[ty][tx] = p.id
        what = "the ancient ruins at " if MAP[ty][tx] == "R" else ""
        frm = " from " + g.players[old].name if old >= 0 else ""
        broadcast("LOG %s's %s took %s%s%s." % (p.name, u.kind, what, cell_name(tx, ty), frm))
        broadcast("FX CLAIM %d %d" % (tx, ty))
    else:
        broadcast("LOG %s's %s moved to %s." % (p.name, u.kind, cell_name(tx, ty)))


def act_attack(p, ux, uy, tx, ty):
    g = game
    u = unit_at(ux, uy)
    if not u or u.owner != p.id:
        return "There is no unit of yours on %s." % cell_name(ux, uy)
    if u.attacked:
        return "That %s has already attacked this turn." % u.kind
    hp, atk, rng = UNITS[u.kind][1], UNITS[u.kind][2], UNITS[u.kind][3]
    d = distance(ux, uy, tx, ty)
    if d < 1 or d > rng:
        return "%s is out of range (a %s reaches %d tile%s)." % (cell_name(tx, ty), u.kind, rng, "" if rng == 1 else "s")
    target = unit_at(tx, ty)
    b = g.buildings.get((tx, ty))
    if target and target.owner != p.id:
        dmg = max(1, atk - (1 if MAP[ty][tx] == "F" else 0))
        target.hp -= dmg
        u.attacked = True
        broadcast("FX HIT %d %d -%d" % (tx, ty, dmg))
        broadcast("LOG %s's %s hit the %s at %s for %d." % (p.name, u.kind, target.kind, cell_name(tx, ty), dmg))
        if target.hp <= 0:
            kill_unit(target, "was defeated", p.id)
        elif d <= UNITS[target.kind][3]:
            back = max(1, UNITS[target.kind][2] // 2)
            u.hp -= back
            broadcast("FX HIT %d %d -%d" % (ux, uy, back))
            if u.hp <= 0:
                kill_unit(u, "fell in the counterattack", target.owner)
    elif b and b.owner != p.id:
        dmg = atk * (SIEGE_BONUS if u.kind == "catapult" else 1)
        b.hp -= dmg
        u.attacked = True
        broadcast("FX HIT %d %d -%d" % (tx, ty, dmg))
        broadcast("LOG %s's %s hit %s's %s at %s for %d." % (p.name, u.kind, g.players[b.owner].name,
                                                                 b.kind, cell_name(tx, ty), dmg))
        if b.hp <= 0:
            del g.buildings[(tx, ty)]
            broadcast("FX BOOM %d %d" % (tx, ty))
            if b.kind == "castle":
                conquer_kingdom(p, b.owner)
                return "OVER"
            p.glory += GLORY_BUILDING
            broadcast("LOG The %s at %s was destroyed! +%d glory for %s" % (b.kind, cell_name(tx, ty),
                                                                          GLORY_BUILDING, p.name))
    else:
        return "There is no enemy unit or building on %s." % cell_name(tx, ty)


def conquer_kingdom(p, loser_id):
    g = game
    loser = g.players[loser_id]
    broadcast("LOG %s's castle has fallen! The whole kingdom of %s is destroyed." % (loser.name, loser.name))
    for u in [u for u in g.units if u.owner == loser_id]:
        g.units.remove(u)
        broadcast("FX DEATH %d %d" % (u.x, u.y))
    for key, b in list(g.buildings.items()):
        if b.owner == loser_id:
            del g.buildings[key]
            broadcast("FX BOOM %d %d" % (b.x, b.y))
    taken = 0
    for y in range(H):
        for x in range(W):
            if g.owner[y][x] == loser_id:
                g.owner[y][x] = p.id
                taken += 1
    broadcast("LOG %s takes all %d provinces of %s." % (p.name, taken, loser.name))
    game_over(p, "destroyed %s's castle and the whole kingdom fell" % loser.name)


def act_recruit(p, kind, x, y):
    g = game
    if kind not in UNITS:
        return "Unknown unit."
    cost = UNITS[kind][0]
    if not afford(p, cost):
        return "A %s costs %s." % (kind, cost_text(cost))
    if not land(x, y) or g.owner[y][x] != p.id or unit_at(x, y):
        return "Recruit on a free tile of your own land."
    b = g.buildings.get((x, y))
    if b and b.kind == "castle":
        return "Units cannot stand on a castle."
    near = any(b.owner == p.id and b.kind in ("castle", "barracks") and max(abs(b.x - x), abs(b.y - y)) <= 1
               for b in g.buildings.values())
    if not near:
        return "New units appear next to your castle or a barracks."
    pay(p, cost)
    g.units.append(Unit(kind, x, y, p.id))
    broadcast("FX RECRUIT %d %d" % (x, y))
    broadcast("LOG %s recruited %s %s at %s." % (p.name, "an" if kind[0] in "aeiou" else "a", kind, cell_name(x, y)))


def act_build(p, kind, x, y):
    g = game
    if kind not in BUILDINGS or kind == "castle":
        return "Unknown building."
    cost, hp, allowed, income = BUILDINGS[kind]
    if not afford(p, cost):
        return "A %s costs %s." % (kind, cost_text(cost))
    if not inside(x, y) or g.owner[y][x] != p.id:
        return "Build on your own land."
    if (x, y) in g.buildings:
        return "There is already a building on %s." % cell_name(x, y)
    if MAP[y][x] not in allowed:
        names = {".": "plains", "F": "forest", "H": "hills"}
        return "A %s can only be built on %s." % (kind, " or ".join(names[c] for c in allowed))
    pay(p, cost)
    g.buildings[(x, y)] = Building(kind, x, y, p.id)
    broadcast("FX BUILD %d %d" % (x, y))
    broadcast("LOG %s built a %s at %s." % (p.name, kind, cell_name(x, y)))


def act_claim(p, x, y):
    g = game
    if not land(x, y) or g.owner[y][x] != NEUTRAL:
        return "You can only claim free land."
    if not any(inside(x + dx, y + dy) and g.owner[y + dy][x + dx] == p.id
               for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
        return "Claimed land must touch your kingdom."
    if p.res["food"] < CLAIM_FOOD:
        return "Claiming land costs %d food." % CLAIM_FOOD
    p.res["food"] -= CLAIM_FOOD
    g.owner[y][x] = p.id
    broadcast("FX CLAIM %d %d" % (x, y))
    broadcast("LOG %s claimed %s%s." % (p.name, "the ancient ruins at " if MAP[y][x] == "R" else "", cell_name(x, y)))


ACTIONS_TABLE = {"MOVE": (act_move, "iiii"), "ATTACK": (act_attack, "iiii"),
                 "RECRUIT": (act_recruit, "sii"), "BUILD": (act_build, "sii"), "CLAIM": (act_claim, "ii")}


def do_action(p, func, args, costs_order):
    g = game
    problem = func(p, *args)
    if problem:
        return problem
    if costs_order:
        g.actions -= 1
        log("   %s has %d order%s left." % (p.name, g.actions, "" if g.actions == 1 else "s"))
    send_state()
    return None


SIEGE_ARMY = 4
AI_MAX_UNITS = 8
AI_DEFEND = 3


def ai_goals(u):
    g = game
    pid, enemy = u.owner, 1 - u.owner
    hx, hy = CASTLES[pid]
    raiders = [(t.x, t.y) for t in g.units if t.owner == enemy and distance(t.x, t.y, hx, hy) <= AI_DEFEND]
    if raiders and distance(u.x, u.y, hx, hy) <= AI_DEFEND + 2:
        return raiders
    army = sum(1 for t in g.units if t.owner == pid)
    if army >= SIEGE_ARMY or castle_hp(enemy) < BUILDINGS["castle"][1] or g.round >= 4:
        return [CASTLES[enemy]]
    goals = [(x, y) for y in range(H) for x in range(W) if MAP[y][x] == "R" and g.owner[y][x] != pid]
    goals += [(t.x, t.y) for t in g.units if t.owner == enemy]
    goals.append(CASTLES[enemy])
    return goals


def ai_step(p):
    g = game
    pid, enemy = p.id, 1 - p.id
    mine = [u for u in g.units if u.owner == pid]
    random.shuffle(mine)

    for u in mine:
        if u.attacked:
            continue
        rng = UNITS[u.kind][3]
        options = [(1, t.hp, t.x, t.y) for t in g.units
                   if t.owner == enemy and 1 <= distance(u.x, u.y, t.x, t.y) <= rng]
        options += [(0 if b.kind == "castle" else 2, b.hp, b.x, b.y) for b in g.buildings.values()
                    if b.owner == enemy and 1 <= distance(u.x, u.y, b.x, b.y) <= rng]
        if options:
            _, _, tx, ty = min(options)
            return do_action(p, act_attack, (u.x, u.y, tx, ty), False) or None

    for u in mine:
        reach = [] if u.moved else reachable(u)
        if not reach:
            continue
        goals = ai_goals(u)
        want = UNITS[u.kind][3]

        def far(c):
            return max(0, min(distance(c[0], c[1], gx, gy) for gx, gy in goals) - want)
        best = min(reach, key=lambda c: (far(c), g.owner[c[1]][c[0]] == pid, random.random()))
        if far(best) < far((u.x, u.y)) or (g.owner[best[1]][best[0]] != pid and far(best) <= far((u.x, u.y))):
            return do_action(p, act_move, (u.x, u.y, best[0], best[1]), False) or None

    if g.actions <= 0:
        return "DONE"

    cx, cy = CASTLES[pid]
    spots = [(x, y) for y in range(cy - 1, cy + 2) for x in range(cx - 1, cx + 2)
             if (x, y) != (cx, cy) and land(x, y) and g.owner[y][x] == pid and not unit_at(x, y)]
    kinds = [k for k in ("knight", "soldier", "archer", "catapult") if afford(p, UNITS[k][0])]
    if spots and kinds and len(mine) < AI_MAX_UNITS:
        x, y = random.choice(spots)
        return do_action(p, act_recruit, (random.choice(kinds), x, y), True) or None

    for kind, terrain in random.sample([("mine", "H"), ("farm", ".")], 2):
        free = [(x, y) for y in range(H) for x in range(W)
                if g.owner[y][x] == pid and MAP[y][x] == terrain and (x, y) not in g.buildings]
        if free and afford(p, BUILDINGS[kind][0]):
            x, y = random.choice(free)
            return do_action(p, act_build, (kind, x, y), True) or None

    if p.res["food"] >= CLAIM_FOOD:
        options = [({"R": 0, "H": 1, "F": 2}.get(MAP[y][x], 3), random.random(), x, y)
                   for y in range(H) for x in range(W)
                   if land(x, y) and g.owner[y][x] == NEUTRAL and any(
                       inside(x + dx, y + dy) and g.owner[y + dy][x + dx] == pid
                       for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))]
        if options:
            _, _, x, y = min(options)
            return do_action(p, act_claim, (x, y), True) or None
    return "DONE"


def on_forward(p):
    g = game
    if g.state != "playing":
        send(p, "ERROR The game has not started.")
        return
    if g.forward:
        return
    g.forward = True
    broadcast("FORWARD")
    broadcast("LOG %s pressed Forward: the computer plays both kingdoms to the end." % p.name)
    t = Thread(target=fast_forward, args=(g,))
    t.daemon = True
    t.start()


def fast_forward(g):
    while True:
        time.sleep(FORWARD_DELAY)
        with lock:
            if game is not g or g.state != "playing":
                return
            p = g.players[g.turn_of]
            result = ai_step(p)
            if result == "OVER":
                return
            if result is not None:
                start_turn(1 - g.turn_of)


def on_action(p, cmd, rest):
    g = game
    if g.state != "playing":
        send(p, "ERROR The game has not started.")
        return
    if g.forward:
        send(p, "ERROR The computer is finishing the game.")
        return
    if g.turn_of != p.id:
        send(p, "ERROR It is not your turn.")
        return
    if cmd in ORDER_ACTIONS and g.actions <= 0:
        send(p, "ERROR You have no orders left this turn. Your units can still move and attack.")
        return
    func, kinds = ACTIONS_TABLE[cmd]
    parts = rest.split()
    try:
        args = [int(v) if k == "i" else v.lower() for k, v in zip(kinds, parts)]
        if len(args) != len(kinds):
            raise ValueError
    except ValueError:
        send(p, "ERROR Bad %s message." % cmd)
        return
    problem = do_action(p, func, args, cmd in ORDER_ACTIONS)
    if problem and problem != "OVER":
        send(p, "ERROR " + problem)


def on_end_turn(p):
    g = game
    if g.state != "playing" or g.turn_of != p.id or g.forward:
        send(p, "ERROR It is not your turn.")
        return
    log("%s ended the turn." % p.name)
    start_turn(1 - p.id)


def on_disconnect(p):
    if p is None or p not in game.players:
        return
    log("%s disconnected" % p.name)
    if game.state == "lobby":
        game.players.remove(p)
        send_lobby()
        return
    p.left = True
    others = [q for q in game.players if q is not p]
    game_over(others[0] if others else None, "%s left the game" % p.name)


def handle(cs, p, line):
    if p is not None and p not in game.players:
        return p, False
    cmd, _, rest = line.partition(" ")
    cmd = cmd.upper()

    if cmd == "JOIN":
        if p is not None:
            return p, True
        if game.state != "lobby":
            cs.sendall(b"ERROR A game is already running. Try again when it ends.\n")
            return None, False
        name = "".join(ch for ch in rest if ch.isascii() and (ch.isalnum() or ch in "-_"))[:12] or "Player"
        if any(q.name == name for q in game.players):
            name = name[:10] + "2"
        p = Player(cs, name)
        game.players.append(p)
        log("%s joined the lobby (%d/2)" % (name, len(game.players)))
        send_lobby()
        if len(game.players) == 2:
            start_game()
        return p, True

    if p is None:
        cs.sendall(b"ERROR Send JOIN <name> first\n")
        return None, True
    if cmd in ACTIONS_TABLE:
        on_action(p, cmd, rest)
    elif cmd == "END":
        on_end_turn(p)
    elif cmd == "FORWARD":
        on_forward(p)
    elif cmd == "CHAT":
        text = rest.strip()[:200]
        if text:
            broadcast("CHAT %d %s" % (p.id, text))
            log("[chat] %s: %s" % (p.name, text))
    elif cmd == "QUIT":
        return p, False
    else:
        send(p, "ERROR Unknown command " + cmd)
    return p, True


def f(cs, i):
    print("Procesez client" + str(i))
    p = None
    buf = b""
    keep = True
    try:
        while keep:
            b = cs.recv(1024)
            if not b:
                break
            buf += b
            if len(buf) > 65536:
                break
            while keep and b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.decode("utf-8", "replace").strip()
                if text:
                    with lock:
                        p, keep = handle(cs, p, text)
    except OSError:
        pass
    with lock:
        on_disconnect(p)
    try:
        cs.close()
    except OSError:
        pass
    print("Client" + str(i) + " closed")


def answer_discovery():
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        u.bind(("0.0.0.0", PORT + 1))
    except OSError:
        log("(automatic discovery is off: UDP port %d is busy)" % (PORT + 1))
        return
    while True:
        try:
            data, addr = u.recvfrom(100)
            if data.strip() == b"KINGDOMS?":
                u.sendto(b"KINGDOMS! %d" % PORT, addr)
        except OSError:
            pass


def my_addresses():
    found = []
    try:
        t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        t.connect(("8.8.8.8", 80))
        found.append(t.getsockname()[0])
        t.close()
    except OSError:
        pass
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            if info[4][0] not in found:
                found.append(info[4][0])
    except OSError:
        pass
    return [ip for ip in found if not ip.startswith("127.")]


Thread(target=answer_discovery, daemon=True).start()

s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.bind(("0.0.0.0", PORT))
s.listen(5)
s.settimeout(1.0)
log("Kingdoms in Ruins server on port %d, waiting for 2 players" % PORT)
ips = my_addresses()
if ips:
    print("")
    print("   Players on other computers find this server by themselves.")
    print("   If that does not work, they type this IP:   %s" % ips[0])
    if len(ips) > 1:
        print("   (other addresses of this computer: %s)" % ", ".join(ips[1:]))
    print("")
i = 0
try:
    while (1 == 1):
        try:
            cs, addr = s.accept()
        except socket.timeout:
            continue
        i = i + 1
        t = Thread(target=f, args=(cs, i,))
        t.daemon = True
        t.start()
except KeyboardInterrupt:
    log("Server stopped")