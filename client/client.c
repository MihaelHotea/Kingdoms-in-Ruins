#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#define CLOSE_SOCKET closesocket
#define MSG_NOSIGNAL 0
#endif
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifndef _WIN32
#include <glib-unix.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <ifaddrs.h>
#include <net/if.h>
#define CLOSE_SOCKET close
#endif

#ifndef PORT
#define PORT 7777
#endif
#define MAXW 20
#define MAXH 16
#define MAXUNITS 160

#define CELL     46
#define BOARD_X  38
#define BOARD_Y  96
#define PANEL_W  380
#define PIXW     (MAXW * CELL)
#define PIXH     (MAXH * CELL)
#define WARP     (CELL * 0.42)

enum { ST_OFFLINE, ST_LOBBY, ST_PLAYING, ST_OVER };
enum { GOLD, WOOD, FOOD };
enum { MODE_NONE, MODE_RECRUIT, MODE_BUILD, MODE_CLAIM };

#define NUT 4
#define NBT 5
#define B_CASTLE 4
static const char *UNIT_ID[NUT] = { "soldier", "archer", "knight", "catapult" };
static const char *UNIT_NAME[NUT] = { "Soldier", "Archer", "Knight", "Catapult" };
static const char *BUILD_ID[NBT] = { "farm", "mine", "tower", "barracks", "castle" };
static const char *BUILD_NAME[NBT] = { "Farm", "Mine", "Tower", "Barracks", "Castle" };

typedef struct { int cost[3], hp, atk, range, move; } UnitType;
typedef struct { int cost[3], hp, income[3]; char terrain[8]; } BuildType;
typedef struct { int type, x, y, owner, hp, canMove, canAttack; } Unit;
typedef struct { int type, x, y, owner, hp; } Building;

static const int PCOL[2]   = { 0x2B5DB8, 0xB3261E };
static const int PLIGHT[2] = { 0xDCE6F7, 0xF6DAD6 };
static const char *PCOLNAME[2] = { "Blue", "Red" };

#define C_BG     0xEFE4CC
#define C_CARD   0xFBF4E2
#define C_TEXT   0x3B2A1A
#define C_MUTED  0x7A6248
#define C_LINE   0xCDB98F
#define C_GOLD   0xC9A24A
#define C_SELECT 0xFACC15

static GtkWidget *g_win, *g_board, *g_panel, *g_entryName, *g_entryHost, *g_btnConnect;
static GtkWidget *g_btnUnit[NUT], *g_btnBuild[NBT - 1], *g_btnClaim, *g_btnEnd, *g_btnForward;
static GtkWidget *g_logView, *g_entryChat, *g_btnSend;
static GtkTextBuffer *g_logBuf;
static GtkTextMark *g_logEnd;

static int g_sock = -1;
static int g_connected = 0;
static guint g_watch = 0;
static char g_rbuf[32768];
static int g_rlen = 0;

static UnitType g_ut[NUT];
static BuildType g_bt[NBT];
static int g_claimFood = 2;

static int g_state = ST_OFFLINE;
static int g_myId = -1, g_joined = 0, g_nplayers = 0;
static char g_names[2][32];
static int g_W = 14, g_H = 10, g_maxRounds = 10, g_maxActions = 3, g_ruinsToWin = 4;
static int g_scoreToWin = 0, g_turnSeconds = 40;
static gint64 g_deadline = 0;
static guint g_clockTimer = 0;
static int g_forward = 0;
static char g_terrain[MAXH][MAXW];
static int g_own[MAXH][MAXW];
static Unit g_units[MAXUNITS];
static int g_nunits = 0;
static Building g_blds[MAXUNITS];
static int g_nblds = 0;
static int g_turnOf = -1, g_round = 0, g_actions = 0;
static int g_res[2][3], g_score[2], g_ruins[2];
static int g_haveMap = 0;
static int g_winner = -1;
static char g_overReason[200];

static int g_mode = MODE_NONE, g_modeType = -1;
static int g_selX = -1, g_selY = -1;

static short g_tileOf[PIXH][PIXW];
static cairo_surface_t *g_baseSurf;
static cairo_surface_t *g_ownSurf;
static cairo_surface_t *g_hlSurf;
static int g_baseDirty = 1, g_ownDirty = 1, g_hlValid = 0;
static signed char g_hl[MAXH][MAXW];

typedef struct { char kind[12]; int x, y; char text[32]; gint64 start; } Effect;
static Effect g_fx[64];
static int g_nfx = 0;
static guint g_fxTimer = 0;
#define FX_TIME 1300000

static int Dark(int c)
{
    return (((c >> 16) & 255) * 6 / 10) << 16 | (((c >> 8) & 255) * 6 / 10) << 8 | ((c & 255) * 6 / 10);
}

static int Mix(int c1, int c2, double t)
{
    int r = (int)(((c1 >> 16) & 255) * (1 - t) + ((c2 >> 16) & 255) * t);
    int g = (int)(((c1 >> 8) & 255) * (1 - t) + ((c2 >> 8) & 255) * t);
    int b = (int)((c1 & 255) * (1 - t) + (c2 & 255) * t);
    return r << 16 | g << 8 | b;
}

static int Shade(int c, double f)
{
    int r = (int)(((c >> 16) & 255) * f), g = (int)(((c >> 8) & 255) * f), b = (int)((c & 255) * f);
    return CLAMP(r, 0, 255) << 16 | CLAMP(g, 0, 255) << 8 | CLAMP(b, 0, 255);
}

static const char *PlayerName(int id)
{
    return (id == 0 || id == 1) && g_names[id][0] ? g_names[id] : "?";
}

static int Inside(int x, int y) { return x >= 0 && y >= 0 && x < g_W && y < g_H; }
static int Land(int x, int y) { return Inside(x, y) && g_terrain[y][x] != '~' && g_terrain[y][x] != '^'; }
static int Dist(int ax, int ay, int bx, int by) { return abs(ax - bx) + abs(ay - by); }

static Unit *UnitAt(int x, int y)
{
    int i;
    for (i = 0; i < g_nunits; i++)
        if (g_units[i].x == x && g_units[i].y == y) return &g_units[i];
    return NULL;
}

static Building *BuildingAt(int x, int y)
{
    int i;
    for (i = 0; i < g_nblds; i++)
        if (g_blds[i].x == x && g_blds[i].y == y) return &g_blds[i];
    return NULL;
}

static int MyTurn(void)
{
    return g_connected && g_state == ST_PLAYING && g_turnOf == g_myId && !g_forward;
}

static int CanAct(void)
{
    return MyTurn() && g_actions > 0;
}

static int UnitsReady(void)
{
    int i, n = 0;
    for (i = 0; i < g_nunits; i++)
        if (g_units[i].owner == g_myId && (g_units[i].canMove || g_units[i].canAttack)) n++;
    return n;
}

static int CastleHp(int p)
{
    int i;
    for (i = 0; i < g_nblds; i++)
        if (g_blds[i].type == B_CASTLE && g_blds[i].owner == p) return g_blds[i].hp;
    return 0;
}

static int Afford(const int cost[3])
{
    return g_myId >= 0 && g_res[g_myId][GOLD] >= cost[GOLD] && g_res[g_myId][WOOD] >= cost[WOOD] &&
           g_res[g_myId][FOOD] >= cost[FOOD];
}

static void CostText(const int cost[3], char *buf, int cap)
{
    static const char *L = "gwf";
    int r, n = 0;
    buf[0] = 0;
    for (r = 0; r < 3; r++)
        if (cost[r] > 0) n += snprintf(buf + n, cap - n, "%s%d%c", n ? " " : "", cost[r], L[r]);
    if (!n) snprintf(buf, cap, "free");
}

static int Walkable(int x, int y, int owner)
{
    Building *b;
    if (!Land(x, y) || UnitAt(x, y)) return 0;
    b = BuildingAt(x, y);
    return !b || (b->type != B_CASTLE && b->owner == owner);
}

static void Reachable(const Unit *u, int cost[MAXH][MAXW])
{
    int qx[MAXW * MAXH * 4], qy[MAXW * MAXH * 4], head = 0, tail = 0, x, y, d;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    int move = g_ut[u->type].move;
    for (y = 0; y < MAXH; y++)
        for (x = 0; x < MAXW; x++) cost[y][x] = 99;
    cost[u->y][u->x] = 0;
    qx[tail] = u->x; qy[tail++] = u->y;
    while (head < tail) {
        x = qx[head]; y = qy[head++];
        for (d = 0; d < 4; d++) {
            int nx = x + DX[d], ny = y + DY[d], c;
            if (!Walkable(nx, ny, u->owner)) continue;
            c = cost[y][x] + (g_terrain[ny][nx] == 'F' ? 2 : 1);
            if (c <= move && c < cost[ny][nx] && tail < MAXW * MAXH * 4) {
                cost[ny][nx] = c;
                qx[tail] = nx; qy[tail++] = ny;
            }
        }
    }
    cost[u->y][u->x] = 99;
}

static int CanHit(const Unit *u, int x, int y)
{
    Unit *t = UnitAt(x, y);
    Building *b = BuildingAt(x, y);
    int d = Dist(u->x, u->y, x, y);
    if (!u->canAttack || d < 1 || d > g_ut[u->type].range) return 0;
    return (t && t->owner != u->owner) || (b && b->owner != u->owner);
}

static int ModeTargetOk(int x, int y)
{
    int i;
    Building *b;
    if (!Inside(x, y)) return 0;
    b = BuildingAt(x, y);
    if (g_mode == MODE_RECRUIT) {
        if (!Land(x, y) || g_own[y][x] != g_myId || UnitAt(x, y) || (b && b->type == B_CASTLE)) return 0;
        for (i = 0; i < g_nblds; i++)
            if (g_blds[i].owner == g_myId && (g_blds[i].type == B_CASTLE || g_blds[i].type == 3) &&
                abs(g_blds[i].x - x) <= 1 && abs(g_blds[i].y - y) <= 1)
                return 1;
        return 0;
    }
    if (g_mode == MODE_BUILD)
        return g_own[y][x] == g_myId && !b && strchr(g_bt[g_modeType].terrain, g_terrain[y][x]) != NULL;
    if (g_mode == MODE_CLAIM) {
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        if (!Land(x, y) || g_own[y][x] != -1) return 0;
        for (i = 0; i < 4; i++)
            if (Inside(x + DX[i], y + DY[i]) && g_own[y + DY[i]][x + DX[i]] == g_myId) return 1;
    }
    return 0;
}

static void LogPart(const char *tag, const char *text)
{
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(g_logBuf, &end);
    if (tag) gtk_text_buffer_insert_with_tags_by_name(g_logBuf, &end, text, -1, tag, NULL);
    else gtk_text_buffer_insert(g_logBuf, &end, text, -1);
}

static void LogNewLine(void)
{
    if (gtk_text_buffer_get_char_count(g_logBuf) > 0) LogPart(NULL, "\n");
}

static void LogScroll(void)
{
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(g_logView), g_logEnd, 0.0, FALSE, 0.0, 1.0);
}

static void AddLog(const char *tag, const char *fmt, ...)
{
    va_list ap;
    char *text;
    va_start(ap, fmt);
    text = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    LogNewLine();
    LogPart(tag, text);
    LogScroll();
    printf("%s\n", text);
    fflush(stdout);
    g_free(text);
}

static void SendLine(const char *fmt, ...)
{
    char buf[1024];
    int n, sent = 0;
    va_list ap;
    if (!g_connected) return;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 2) n = (int)sizeof(buf) - 2;
    buf[n++] = '\n';
    while (sent < n) {
        int k = send(g_sock, buf + sent, n - sent, MSG_NOSIGNAL);
        if (k <= 0) return;
        sent += k;
    }
}

static int Connect(const char* host)
{
    struct sockaddr_in server;
    struct timeval tv = { 5, 0 };
    int s = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&tv, sizeof(tv));

    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(PORT);
    if (inet_pton(AF_INET, host, &server.sin_addr) != 1) { 
        CLOSE_SOCKET(s); return -1; 
    }

    if (connect(s, (struct sockaddr*)&server, sizeof(server)) < 0) {
        CLOSE_SOCKET(s);
        return -1;
    }
    return s;
}

static int DefaultGateway(char *out, socklen_t cap)
{
#ifdef _WIN32
    (void)out;
    (void)cap;
    return 0;
#else
    FILE *f = fopen("/proc/net/route", "r");
    char line[256], iface[64];
    unsigned long dest, gw;
    if (!f) return 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%63s %lx %lx", iface, &dest, &gw) == 3 && dest == 0 && gw != 0) {
            struct in_addr a;
            a.s_addr = (in_addr_t)gw;
            inet_ntop(AF_INET, &a, out, cap);
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
#endif
}

static void AskEveryNetwork(int u)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(PORT + 1);
    to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    sendto(u, "KINGDOMS?", 9, 0, (struct sockaddr *)&to, sizeof(to));
#ifdef _WIN32
    {
        ULONG size = 32768;
        IP_ADAPTER_ADDRESSES *list = (IP_ADAPTER_ADDRESSES *)malloc(size), *a;
        if (list && GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                         GAA_FLAG_SKIP_DNS_SERVER, NULL, list, &size) == NO_ERROR) {
            for (a = list; a; a = a->Next) {
                IP_ADAPTER_UNICAST_ADDRESS *ua;
                if (a->OperStatus != IfOperStatusUp) continue;
                for (ua = a->FirstUnicastAddress; ua; ua = ua->Next) {
                    struct sockaddr_in *ip = (struct sockaddr_in *)ua->Address.lpSockaddr;
                    ULONG bits = ua->OnLinkPrefixLength;
                    if (ip->sin_family != AF_INET || bits == 0 || bits > 30) continue;
                    to.sin_addr.s_addr = ip->sin_addr.s_addr | ~htonl(0xFFFFFFFFu << (32 - bits));
                    sendto(u, "KINGDOMS?", 9, 0, (struct sockaddr *)&to, sizeof(to));
                }
            }
        }
        free(list);
    }
#else
    {
        struct ifaddrs *ifs, *i;
        if (getifaddrs(&ifs) == 0) {
            for (i = ifs; i; i = i->ifa_next)
                if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_BROADCAST) &&
                    i->ifa_broadaddr) {
                    to.sin_addr = ((struct sockaddr_in *)i->ifa_broadaddr)->sin_addr;
                    sendto(u, "KINGDOMS?", 9, 0, (struct sockaddr *)&to, sizeof(to));
                }
            freeifaddrs(ifs);
        }
    }
#endif
}

static int Discover(char *out, socklen_t cap)
{
    int u = (int)socket(AF_INET, SOCK_DGRAM, 0), yes = 1, n, found = 0;
    struct sockaddr_in from;
    socklen_t flen = sizeof(from);
    struct timeval tv = { 1, 500000 };
    fd_set rf;
    char buf[64];
    if (u < 0) return 0;
    setsockopt(u, SOL_SOCKET, SO_BROADCAST, (char *)&yes, sizeof(yes));
    AskEveryNetwork(u);
    FD_ZERO(&rf);
    FD_SET(u, &rf);
    if (select(u + 1, &rf, NULL, NULL, &tv) > 0 &&
        (n = recvfrom(u, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &flen)) > 0) {
        buf[n] = 0;
        if (strncmp(buf, "KINGDOMS!", 9) == 0) {
            inet_ntop(AF_INET, &from.sin_addr, out, cap);
            found = 1;
        }
    }
    CLOSE_SOCKET(u);
    return found;
}

static void SetColor(cairo_t *cr, int c)
{
    cairo_set_source_rgb(cr, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0);
}

static void SetColorA(cairo_t *cr, int c, double alpha)
{
    cairo_set_source_rgba(cr, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, alpha);
}

static void Rect(cairo_t *cr, double x, double y, double w, double h, int c)
{
    SetColor(cr, c);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

static void Triangle(cairo_t *cr, double x1, double y1, double x2, double y2, double x3, double y3, int c)
{
    SetColor(cr, c);
    cairo_move_to(cr, x1, y1);
    cairo_line_to(cr, x2, y2);
    cairo_line_to(cr, x3, y3);
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void Line(cairo_t *cr, double x1, double y1, double x2, double y2, int c, double w)
{
    SetColor(cr, c);
    cairo_set_line_width(cr, w);
    cairo_move_to(cr, x1, y1);
    cairo_line_to(cr, x2, y2);
    cairo_stroke(cr);
}

static void Circle(cairo_t *cr, double cx, double cy, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
}

static void RoundPath(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}

static void RoundBox(cairo_t *cr, double x, double y, double w, double h, int fill, int border, double lw)
{
    RoundPath(cr, x, y, w, h, 10);
    SetColor(cr, fill);
    cairo_fill_preserve(cr);
    SetColor(cr, border);
    cairo_set_line_width(cr, lw);
    cairo_stroke(cr);
}

static PangoLayout *MakeText(cairo_t *cr, const char *font, const char *text)
{
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, text, -1);
    pango_font_description_free(fd);
    return l;
}

static void Text(cairo_t *cr, double x, double y, const char *font, int color, int align, const char *text)
{
    PangoLayout *l = MakeText(cr, font, text);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    SetColor(cr, color);
    cairo_move_to(cr, align == 1 ? x - w / 2.0 : (align == 2 ? x - w : x), y);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

static void TextMid(cairo_t *cr, double cx, double cy, const char *font, int color, const char *text)
{
    PangoLayout *l = MakeText(cr, font, text);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    SetColor(cr, color);
    cairo_move_to(cr, cx - w / 2.0, cy - h / 2.0);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

static void TextBox(cairo_t *cr, double x, double y, double width, const char *font, int color,
                    int ellipsize, const char *text)
{
    PangoLayout *l = MakeText(cr, font, text);
    pango_layout_set_width(l, (int)(width * PANGO_SCALE));
    if (ellipsize) pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    else pango_layout_set_wrap(l, PANGO_WRAP_WORD);
    SetColor(cr, color);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

static int TextWidth(cairo_t *cr, const char *font, const char *text)
{
    PangoLayout *l = MakeText(cr, font, text);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    g_object_unref(l);
    return w;
}

static void HealthBar(cairo_t *cr, double x, double y, double w, int hp, int max)
{
    double f = max > 0 ? (double)hp / max : 0;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    Rect(cr, x, y, w, 5, 0x2A1E12);
    Rect(cr, x + 1, y + 1, (w - 2) * f, 3, f > 0.6 ? 0x4CAF50 : (f > 0.3 ? 0xE0A526 : 0xD84332));
}

static double TileX(int x) { return BOARD_X + x * CELL; }
static double TileY(int y) { return BOARD_Y + y * CELL; }

static double Rnd(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
}

static double Noise(double x, double y)
{
    int xi = (int)x, yi = (int)y;
    double fx = x - xi, fy = y - yi;
    double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    double a = Rnd(xi, yi), b = Rnd(xi + 1, yi), c = Rnd(xi, yi + 1), d = Rnd(xi + 1, yi + 1);
    return a + (b - a) * sx + (c - a) * sy + (a - b - c + d) * sx * sy;
}

static double Wiggle(double x, double y)
{
    return (2 * Noise(x, y) + Noise(x * 2.3 + 11, y * 2.3 + 7)) / 3;
}

static void BuildTileMap(void)
{
    int bw = g_W * CELL, bh = g_H * CELL, px, py;
    for (py = 0; py < bh; py++)
        for (px = 0; px < bw; px++) {
            double wx = (Wiggle(px / 26.0, py / 26.0) - 0.5) * 2 * WARP;
            double wy = (Wiggle(px / 26.0 + 60, py / 26.0 + 60) - 0.5) * 2 * WARP;
            int tx = (int)((px + wx) / CELL), ty = (int)((py + wy) / CELL);
            tx = CLAMP(tx, 0, g_W - 1);
            ty = CLAMP(ty, 0, g_H - 1);
            g_tileOf[py][px] = (short)(ty * g_W + tx);
        }
}

static int WaterPx(int px, int py)
{
    int t;
    if (px < 0 || py < 0 || px >= g_W * CELL || py >= g_H * CELL) return 1;
    t = g_tileOf[py][px];
    return g_terrain[t / g_W][t % g_W] == '~';
}

static void Put(unsigned char *row, int px, int c, double alpha)
{
    guint32 a = (guint32)(alpha * 255 + 0.5);
    guint32 r = ((c >> 16) & 255) * a / 255, g = ((c >> 8) & 255) * a / 255, b = (c & 255) * a / 255;
    ((guint32 *)row)[px] = a << 24 | r << 16 | g << 8 | b;
}

static void Tree(cairo_t *cr, double x, double y, double s)
{
    Rect(cr, x - s * 0.07, y, s * 0.14, s * 0.32, 0x5B3A1E);
    SetColor(cr, 0x3D6B2C);
    Circle(cr, x, y - s * 0.06, s * 0.30);
    cairo_fill_preserve(cr);
    SetColor(cr, 0x24401A);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    SetColor(cr, 0x7DA653);
    Circle(cr, x - s * 0.10, y - s * 0.16, s * 0.10);
    cairo_fill(cr);
}

static void Hill(cairo_t *cr, double x, double y, double w)
{
    int i;
    cairo_move_to(cr, x - w / 2, y);
    cairo_curve_to(cr, x - w / 2, y - w * 0.55, x + w / 2, y - w * 0.55, x + w / 2, y);
    cairo_close_path(cr);
    SetColor(cr, 0xC9AE73);
    cairo_fill_preserve(cr);
    SetColor(cr, 0x7E6237);
    cairo_set_line_width(cr, 1.3);
    cairo_stroke(cr);
    for (i = 0; i < 3; i++)
        Line(cr, x + w * (0.08 + i * 0.11), y - 2, x + w * (0.02 + i * 0.11), y - w * 0.16, 0x8C7046, 1);
}

static void Peak(cairo_t *cr, double x, double y, double w, double h)
{
    Triangle(cr, x - w / 2, y, x, y - h, x, y, 0xD3C5AE);
    Triangle(cr, x, y - h, x + w / 2, y, x, y, 0x85735E);
    Triangle(cr, x - w * 0.13, y - h * 0.70, x, y - h, x + w * 0.13, y - h * 0.70, 0xFBFAF7);
    SetColor(cr, 0x4D4034);
    cairo_set_line_width(cr, 1.3);
    cairo_move_to(cr, x - w / 2, y);
    cairo_line_to(cr, x, y - h);
    cairo_line_to(cr, x + w / 2, y);
    cairo_stroke(cr);
}

static void DrawSymbols(cairo_t *cr, int x, int y)
{
    double c = CELL, cx = x * c + c / 2, cy = y * c + c / 2;
    double jx = (Rnd(x * 5 + 1, y * 3 + 2) - 0.5) * c * 0.10, jy = (Rnd(x * 7 + 3, y * 5 + 4) - 0.5) * c * 0.10;
    int k;
    switch (g_terrain[y][x]) {
    case 'F': {
        static const double P[5][2] = { { -0.22, -0.10 }, { 0.14, -0.20 }, { -0.04, 0.06 }, { 0.24, 0.10 }, { -0.20, 0.24 } };
        for (k = 0; k < 5; k++)
            Tree(cr, cx + P[k][0] * c + jx, cy + P[k][1] * c + jy, c * 0.42);
        break;
    }
    case 'H':
        Hill(cr, cx - c * 0.14 + jx, cy + c * 0.10 + jy, c * 0.42);
        Hill(cr, cx + c * 0.16 + jx, cy + c * 0.24 + jy, c * 0.38);
        SetColor(cr, 0xE8B923);
        Circle(cr, cx - c * 0.12 + jx, cy + c * 0.02 + jy, 2);
        Circle(cr, cx + c * 0.18 + jx, cy + c * 0.16 + jy, 1.6);
        cairo_fill(cr);
        break;
    case '^':
        Peak(cr, cx - c * 0.20 + jx, cy + c * 0.32, c * 0.46, c * 0.44);
        Peak(cr, cx + c * 0.08 + jx, cy + c * 0.34, c * 0.66, c * 0.66);
        break;
    case 'R': {
        static const double COL[3][2] = { { -0.17, 0.38 }, { 0.0, 0.50 }, { 0.17, 0.26 } };
        double dash[2] = { 3, 3 };
        SetColor(cr, C_GOLD);
        cairo_set_line_width(cr, 1.8);
        cairo_set_dash(cr, dash, 2, 0);
        Circle(cr, cx, cy, c * 0.42);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
        cairo_save(cr);
        cairo_translate(cr, cx, cy + c * 0.24);
        cairo_scale(cr, 1, 0.35);
        Circle(cr, 0, 0, c * 0.30);
        cairo_restore(cr);
        SetColor(cr, 0x8F8466);
        cairo_fill(cr);
        for (k = 0; k < 3; k++) {
            double l = cx + COL[k][0] * c - c * 0.045, top = cy + c * 0.22 - COL[k][1] * c;
            cairo_rectangle(cr, l, top, c * 0.09, COL[k][1] * c);
            SetColor(cr, 0xEFE9D6);
            cairo_fill_preserve(cr);
            SetColor(cr, 0x5E5440);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        }
        Rect(cr, cx - c * 0.24, cy + c * 0.22 - c * 0.42, c * 0.26, c * 0.05, 0xD8D0B8);
        break;
    }
    case '.':
        for (k = 0; k < 2; k++) {
            double gx = cx + (Rnd(x * 11 + k, y * 13) - 0.5) * c * 0.6, gy = cy + (Rnd(x * 17, y * 19 + k) - 0.5) * c * 0.6;
            Line(cr, gx - 3, gy - 4, gx - 1, gy, 0x6C8C38, 1);
            Line(cr, gx, gy - 5, gx, gy, 0x6C8C38, 1);
            Line(cr, gx + 3, gy - 4, gx + 1, gy, 0x6C8C38, 1);
        }
        break;
    }
}

static void BuildBase(void)
{
    static unsigned short dist[PIXH][PIXW];
    int bw = g_W * CELL, bh = g_H * CELL, px, py, stride, x, y;
    unsigned char *data;
    cairo_t *cr;

    BuildTileMap();
    if (g_baseSurf) cairo_surface_destroy(g_baseSurf);
    g_baseSurf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bw, bh);
    cairo_surface_flush(g_baseSurf);
    data = cairo_image_surface_get_data(g_baseSurf);
    stride = cairo_image_surface_get_stride(g_baseSurf);

    for (py = 0; py < bh; py++)
        for (px = 0; px < bw; px++) dist[py][px] = WaterPx(px, py) ? 60000 : 0;
    for (py = 0; py < bh; py++)
        for (px = 0; px < bw; px++) {
            unsigned d = dist[py][px];
            if (px > 0) d = MIN(d, dist[py][px - 1] + 3u);
            if (py > 0) {
                d = MIN(d, dist[py - 1][px] + 3u);
                if (px > 0) d = MIN(d, dist[py - 1][px - 1] + 4u);
                if (px < bw - 1) d = MIN(d, dist[py - 1][px + 1] + 4u);
            }
            dist[py][px] = (unsigned short)d;
        }
    for (py = bh - 1; py >= 0; py--)
        for (px = bw - 1; px >= 0; px--) {
            unsigned d = dist[py][px];
            if (px < bw - 1) d = MIN(d, dist[py][px + 1] + 3u);
            if (py < bh - 1) {
                d = MIN(d, dist[py + 1][px] + 3u);
                if (px < bw - 1) d = MIN(d, dist[py + 1][px + 1] + 4u);
                if (px > 0) d = MIN(d, dist[py + 1][px - 1] + 4u);
            }
            dist[py][px] = (unsigned short)d;
        }

    for (py = 0; py < bh; py++) {
        unsigned char *row = data + py * stride;
        for (px = 0; px < bw; px++) {
            int t = g_tileOf[py][px], tx = t % g_W, ty = t / g_W, col;
            char k = g_terrain[ty][tx];
            double tex = 1 + (Noise(px / 5.0, py / 5.0) - 0.5) * 0.10 + (Noise(px / 19.0 + 40, py / 19.0 + 40) - 0.5) * 0.10;
            if (k == '~') {
                double d = dist[py][px] / 3.0, band = d + (Noise(px / 11.0, py / 11.0) - 0.5) * 8;
                if (d < 7) col = Mix(0x9CCFDD, 0x5B9BC2, d / 7);
                else if (d < 45) col = Mix(0x5B9BC2, 0x2C6494, (d - 7) / 38);
                else col = 0x2C6494;
                if (d > 8 && (int)band % 13 == 0) col = Mix(col, 0xFFFFFF, 0.16);
                if (d < 2.2) col = Mix(col, 0xEAF5F4, 0.55);
                col = Shade(col, 1 + (tex - 1) * 0.5);
            } else {
                double var = 1 + (Rnd(tx * 31 + 7, ty * 17 + 3) - 0.5) * 0.16;
                int coast = 0, edge = 0;
                switch (k) {
                case 'F': col = 0x6F9A47; break;
                case 'H': col = 0xD8C38D; break;
                case '^': col = 0xA6967F; break;
                case 'R': col = 0xBDB98C; break;
                default:  col = 0x9DBB5F; break;
                }
                col = Shade(col, var * tex);
                if (WaterPx(px - 1, py) || WaterPx(px + 1, py) || WaterPx(px, py - 1) || WaterPx(px, py + 1)) coast = 2;
                else if (WaterPx(px - 2, py) || WaterPx(px + 2, py) || WaterPx(px, py - 2) || WaterPx(px, py + 2)) coast = 1;
                if ((px + 1 < bw && g_tileOf[py][px + 1] != t && !WaterPx(px + 1, py)) ||
                    (py + 1 < bh && g_tileOf[py + 1][px] != t && !WaterPx(px, py + 1))) edge = 1;
                if (coast == 2) col = 0x4A4F2B;
                else if (coast == 1) col = Shade(col, 0.8);
                else if (edge) col = Shade(col, 0.70);
            }
            Put(row, px, col, 1.0);
        }
    }
    cairo_surface_mark_dirty(g_baseSurf);

    cr = cairo_create(g_baseSurf);
    for (y = 0; y < g_H; y++)
        for (x = 0; x < g_W; x++) DrawSymbols(cr, x, y);
    cairo_destroy(cr);
    g_baseDirty = 0;
    g_ownDirty = 1;
    g_hlValid = 0;
}

static int OwnerPx(int px, int py)
{
    int t;
    if (px < 0 || py < 0 || px >= g_W * CELL || py >= g_H * CELL) return -3;
    t = g_tileOf[py][px];
    return g_own[t / g_W][t % g_W];
}

static void BuildOwn(void)
{
    int bw = g_W * CELL, bh = g_H * CELL, px, py, stride;
    unsigned char *data;
    if (g_ownSurf) cairo_surface_destroy(g_ownSurf);
    g_ownSurf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bw, bh);
    cairo_surface_flush(g_ownSurf);
    data = cairo_image_surface_get_data(g_ownSurf);
    stride = cairo_image_surface_get_stride(g_ownSurf);
    for (py = 0; py < bh; py++) {
        unsigned char *row = data + py * stride;
        for (px = 0; px < bw; px++) {
            int o = OwnerPx(px, py);
            if (o != 0 && o != 1) { Put(row, px, 0, 0); continue; }
            if (OwnerPx(px - 1, py) != o || OwnerPx(px + 1, py) != o || OwnerPx(px, py - 1) != o || OwnerPx(px, py + 1) != o)
                Put(row, px, Dark(PCOL[o]), 1.0);
            else if (OwnerPx(px - 3, py) != o || OwnerPx(px + 3, py) != o || OwnerPx(px, py - 3) != o ||
                     OwnerPx(px, py + 3) != o || OwnerPx(px - 2, py) != o || OwnerPx(px + 2, py) != o ||
                     OwnerPx(px, py - 2) != o || OwnerPx(px, py + 2) != o)
                Put(row, px, PCOL[o], 0.85);
            else
                Put(row, px, PCOL[o], 0.20);
        }
    }
    cairo_surface_mark_dirty(g_ownSurf);
    g_ownDirty = 0;
}

static void ComputeHighlights(signed char hl[MAXH][MAXW])
{
    int x, y;
    memset(hl, 0, sizeof(signed char) * MAXH * MAXW);
    if (!MyTurn()) return;
    if (g_mode != MODE_NONE) {
        for (y = 0; y < g_H; y++)
            for (x = 0; x < g_W; x++)
                if (ModeTargetOk(x, y)) hl[y][x] = 3;
    } else if (g_selX >= 0) {
        Unit *sel = UnitAt(g_selX, g_selY);
        static int cost[MAXH][MAXW];
        if (!sel) return;
        if (sel->canMove) {
            Reachable(sel, cost);
            for (y = 0; y < g_H; y++)
                for (x = 0; x < g_W; x++)
                    if (cost[y][x] < 99) hl[y][x] = 1;
        }
        if (sel->canAttack)
            for (y = 0; y < g_H; y++)
                for (x = 0; x < g_W; x++)
                    if (CanHit(sel, x, y)) hl[y][x] = 2;
        hl[g_selY][g_selX] = 4;
    }
}

static int HlPx(int px, int py)
{
    int t;
    if (px < 0 || py < 0 || px >= g_W * CELL || py >= g_H * CELL) return -1;
    t = g_tileOf[py][px];
    return g_hl[t / g_W][t % g_W];
}

static void BuildHighlight(void)
{
    static const int FILL[5] = { 0, 0xFFFFFF, 0xDC2626, 0xFACC15, 0xFACC15 };
    static const int EDGE[5] = { 0, 0xFFFFFF, 0x991B1B, 0xEAB308, 0xFACC15 };
    static const double ALPHA[5] = { 0, 0.30, 0.34, 0.32, 0.0 };
    int bw = g_W * CELL, bh = g_H * CELL, px, py, stride;
    unsigned char *data;
    if (g_hlSurf) cairo_surface_destroy(g_hlSurf);
    g_hlSurf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bw, bh);
    cairo_surface_flush(g_hlSurf);
    data = cairo_image_surface_get_data(g_hlSurf);
    stride = cairo_image_surface_get_stride(g_hlSurf);
    for (py = 0; py < bh; py++) {
        unsigned char *row = data + py * stride;
        for (px = 0; px < bw; px++) {
            int h = HlPx(px, py);
            if (h <= 0) { Put(row, px, 0, 0); continue; }
            if (HlPx(px - 1, py) != h || HlPx(px + 1, py) != h || HlPx(px, py - 1) != h || HlPx(px, py + 1) != h ||
                HlPx(px - 2, py) != h || HlPx(px + 2, py) != h || HlPx(px, py - 2) != h || HlPx(px, py + 2) != h ||
                (h == 4 && (HlPx(px - 3, py) != h || HlPx(px + 3, py) != h || HlPx(px, py - 3) != h || HlPx(px, py + 3) != h)))
                Put(row, px, EDGE[h], 1.0);
            else
                Put(row, px, FILL[h], ALPHA[h]);
        }
    }
    cairo_surface_mark_dirty(g_hlSurf);
}

static void ShieldPath(cairo_t *cr, double cx, double cy, double w, double h)
{
    double l = cx - w / 2, r = cx + w / 2, t = cy - h / 2, b = cy + h / 2;
    cairo_new_path(cr);
    cairo_move_to(cr, l, t);
    cairo_line_to(cr, r, t);
    cairo_line_to(cr, r, cy);
    cairo_curve_to(cr, r, cy + h * 0.30, cx + w * 0.15, b - h * 0.05, cx, b);
    cairo_curve_to(cr, cx - w * 0.15, b - h * 0.05, l, cy + h * 0.30, l, cy);
    cairo_close_path(cr);
}

static void Star(cairo_t *cr, double cx, double cy, double r, int fill, int line)
{
    static const double P[10][2] = { { 0, -1 }, { 0.5878, -0.8090 }, { 0.9511, -0.3090 }, { 0.9511, 0.3090 },
                                     { 0.5878, 0.8090 }, { 0, 1 }, { -0.5878, 0.8090 }, { -0.9511, 0.3090 },
                                     { -0.9511, -0.3090 }, { -0.5878, -0.8090 } };
    int k;
    for (k = 0; k < 10; k++) {
        double rr = (k % 2) ? r * 0.42 : r;
        double px = cx + P[k][0] * rr, py = cy + P[k][1] * rr;
        if (k == 0) cairo_move_to(cr, px, py);
        else cairo_line_to(cr, px, py);
    }
    cairo_close_path(cr);
    SetColor(cr, fill);
    cairo_fill_preserve(cr);
    SetColor(cr, line);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

static void Crown(cairo_t *cr, double cx, double cy, double s, int fill, int line)
{
    cairo_move_to(cr, cx - s * 0.5, cy + s * 0.28);
    cairo_line_to(cr, cx - s * 0.5, cy - s * 0.22);
    cairo_line_to(cr, cx - s * 0.25, cy + s * 0.02);
    cairo_line_to(cr, cx, cy - s * 0.36);
    cairo_line_to(cr, cx + s * 0.25, cy + s * 0.02);
    cairo_line_to(cr, cx + s * 0.5, cy - s * 0.22);
    cairo_line_to(cr, cx + s * 0.5, cy + s * 0.28);
    cairo_close_path(cr);
    SetColor(cr, fill);
    cairo_fill_preserve(cr);
    SetColor(cr, line);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    SetColor(cr, fill);
    Circle(cr, cx - s * 0.5, cy - s * 0.26, s * 0.07);
    Circle(cr, cx, cy - s * 0.40, s * 0.07);
    Circle(cr, cx + s * 0.5, cy - s * 0.26, s * 0.07);
    cairo_fill(cr);
}

static void DrawCastle(cairo_t *cr, const Building *b)
{
    double c = CELL, cx = TileX(b->x) + c / 2, base = TileY(b->y) + c * 0.92;
    double w = c * 0.70, top = base - c * 1.30, pole = cx - w / 2 + 1, kx = cx - c * 0.36;
    int col = PCOL[b->owner & 1], k;
    cairo_pattern_t *cloth;

    for (k = 0; k < 4; k++) Rect(cr, kx + k * c * 0.2, base - c * 0.34, c * 0.12, c * 0.08, 0x8E8577);
    Rect(cr, kx, base - c * 0.27, c * 0.72, c * 0.27, 0x8E8577);
    Rect(cr, cx - c * 0.07, base - c * 0.17, c * 0.14, c * 0.17, 0x3B2A1A);
    SetColor(cr, 0x4A3F33);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, kx, base - c * 0.27, c * 0.72, c * 0.27);
    cairo_stroke(cr);

    Line(cr, pole, top - 4, pole, base - c * 0.27, 0x5B3A1E, 2.5);
    SetColor(cr, 0xE3C46A);
    Circle(cr, pole, top - 5, 3);
    cairo_fill(cr);

    cairo_move_to(cr, pole, top);
    cairo_line_to(cr, pole + w, top);
    cairo_line_to(cr, pole + w, top + c * 0.80);
    cairo_line_to(cr, pole + w / 2, top + c * 0.64);
    cairo_line_to(cr, pole, top + c * 0.80);
    cairo_close_path(cr);
    cloth = cairo_pattern_create_linear(pole, 0, pole + w, 0);
    cairo_pattern_add_color_stop_rgb(cloth, 0.0, ((Dark(col) >> 16) & 255) / 255.0, ((Dark(col) >> 8) & 255) / 255.0, (Dark(col) & 255) / 255.0);
    cairo_pattern_add_color_stop_rgb(cloth, 0.45, ((col >> 16) & 255) / 255.0, ((col >> 8) & 255) / 255.0, (col & 255) / 255.0);
    cairo_pattern_add_color_stop_rgb(cloth, 1.0, ((Dark(col) >> 16) & 255) / 255.0, ((Dark(col) >> 8) & 255) / 255.0, (Dark(col) & 255) / 255.0);
    cairo_set_source(cr, cloth);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(cloth);
    SetColor(cr, 0xE3C46A);
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);
    if (b->owner == 0) Star(cr, pole + w / 2, top + c * 0.32, c * 0.19, 0xF2D16B, 0x8A6A1E);
    else Crown(cr, pole + w / 2, top + c * 0.34, c * 0.38, 0xF2D16B, 0x8A6A1E);
    if (b->hp < g_bt[B_CASTLE].hp) HealthBar(cr, cx - c * 0.36, base + 1, c * 0.72, b->hp, g_bt[B_CASTLE].hp);
}

static void DrawBuilding(cairo_t *cr, const Building *b)
{
    double c = CELL, cx = TileX(b->x) + c / 2, cy = TileY(b->y) + c / 2, r = c * 0.27;
    int col = PCOL[b->owner & 1], ink = 0x4A3420, k;
    if (b->type == B_CASTLE) {
        DrawCastle(cr, b);
        return;
    }
    if (UnitAt(b->x, b->y)) {
        cx -= c * 0.27;
        cy -= c * 0.27;
        r = c * 0.19;
    }
    SetColorA(cr, 0x000000, 0.3);
    Circle(cr, cx + 1.5, cy + 2, r);
    cairo_fill(cr);
    SetColor(cr, 0xF6E7C1);
    Circle(cr, cx, cy, r);
    cairo_fill_preserve(cr);
    SetColor(cr, col);
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);
    switch (b->type) {
    case 0:
        for (k = -1; k <= 1; k++) {
            double x = cx + k * r * 0.35;
            Line(cr, x, cy + r * 0.55, x, cy - r * 0.30, ink, 1.4);
            SetColor(cr, 0xC28A1C);
            Circle(cr, x, cy - r * 0.38, r * 0.12);
            Circle(cr, x, cy - r * 0.14, r * 0.11);
            cairo_fill(cr);
        }
        break;
    case 1:
        Line(cr, cx - r * 0.45, cy + r * 0.50, cx + r * 0.25, cy - r * 0.25, 0x7A4E25, 2.2);
        SetColor(cr, ink);
        cairo_set_line_width(cr, 2.6);
        cairo_move_to(cr, cx - r * 0.18, cy - r * 0.62);
        cairo_curve_to(cr, cx + r * 0.20, cy - r * 0.58, cx + r * 0.55, cy - r * 0.30, cx + r * 0.62, cy + r * 0.10);
        cairo_stroke(cr);
        break;
    case 2:
        Rect(cr, cx - r * 0.26, cy - r * 0.30, r * 0.52, r * 0.85, ink);
        for (k = 0; k < 3; k++) Rect(cr, cx - r * 0.36 + k * r * 0.27, cy - r * 0.52, r * 0.18, r * 0.24, ink);
        Rect(cr, cx - r * 0.08, cy + r * 0.20, r * 0.16, r * 0.35, 0xF6E7C1);
        break;
    case 3:
        Triangle(cr, cx - r * 0.62, cy + r * 0.50, cx, cy - r * 0.45, cx + r * 0.62, cy + r * 0.50, ink);
        Triangle(cr, cx - r * 0.16, cy + r * 0.50, cx, cy + r * 0.05, cx + r * 0.16, cy + r * 0.50, 0xF6E7C1);
        Line(cr, cx, cy - r * 0.45, cx, cy - r * 0.78, ink, 1.2);
        Triangle(cr, cx, cy - r * 0.78, cx + r * 0.30, cy - r * 0.68, cx, cy - r * 0.58, col);
        break;
    }
    if (b->hp < g_bt[b->type].hp) HealthBar(cr, cx - r, cy + r + 2, 2 * r, b->hp, g_bt[b->type].hp);
}

static void DrawUnit(cairo_t *cr, const Unit *u)
{
    double c = CELL, cx = TileX(u->x) + c / 2, cy = TileY(u->y) + c / 2 - 3, w = c * 0.56, h = c * 0.66;
    int col = PCOL[u->owner & 1], ink = 0xFFF6DD;
    int tired = u->owner == g_turnOf && !u->canMove && !u->canAttack && g_state == ST_PLAYING;
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    ShieldPath(cr, cx + 2, cy + 2.5, w, h);
    SetColorA(cr, 0x000000, 0.35);
    cairo_fill(cr);
    ShieldPath(cr, cx, cy, w, h);
    SetColor(cr, tired ? 0x8F8A80 : col);
    cairo_fill_preserve(cr);
    SetColor(cr, 0xE3C46A);
    cairo_set_line_width(cr, 2.2);
    cairo_stroke(cr);
    switch (u->type) {
    case 0:
        Line(cr, cx, cy - c * 0.20, cx, cy + c * 0.07, ink, 3);
        Line(cr, cx - c * 0.09, cy + c * 0.06, cx + c * 0.09, cy + c * 0.06, ink, 2.5);
        Line(cr, cx, cy + c * 0.07, cx, cy + c * 0.15, ink, 2);
        break;
    case 1:
        SetColor(cr, ink);
        cairo_set_line_width(cr, 2.4);
        cairo_arc(cr, cx - c * 0.06, cy, c * 0.17, -1.1, 1.1);
        cairo_stroke(cr);
        Line(cr, cx - c * 0.06 + c * 0.077, cy - c * 0.151, cx - c * 0.06 + c * 0.077, cy + c * 0.151, ink, 1);
        Line(cr, cx - c * 0.17, cy, cx + c * 0.14, cy, ink, 1.8);
        Triangle(cr, cx + c * 0.19, cy, cx + c * 0.12, cy - c * 0.05, cx + c * 0.12, cy + c * 0.05, ink);
        break;
    case 2:
        SetColor(cr, ink);
        cairo_arc(cr, cx, cy - c * 0.03, c * 0.14, G_PI, 2 * G_PI);
        cairo_rectangle(cr, cx - c * 0.14, cy - c * 0.03, c * 0.28, c * 0.17);
        cairo_fill(cr);
        Rect(cr, cx - c * 0.10, cy + c * 0.01, c * 0.20, c * 0.035, tired ? 0x8F8A80 : col);
        Triangle(cr, cx, cy - c * 0.17, cx + c * 0.13, cy - c * 0.27, cx + c * 0.05, cy - c * 0.12, 0xE3C46A);
        break;
    default:
        SetColor(cr, ink);
        cairo_set_line_width(cr, 2);
        Circle(cr, cx - c * 0.07, cy + c * 0.10, c * 0.07);
        cairo_stroke(cr);
        Line(cr, cx - c * 0.19, cy + c * 0.10, cx + c * 0.16, cy + c * 0.10, ink, 2);
        Line(cr, cx - c * 0.02, cy + c * 0.08, cx + c * 0.13, cy - c * 0.17, ink, 2.5);
        SetColor(cr, ink);
        Circle(cr, cx + c * 0.14, cy - c * 0.19, c * 0.045);
        cairo_fill(cr);
        break;
    }
    HealthBar(cr, cx - c * 0.28, cy + h / 2 + 2, c * 0.56, u->hp, g_ut[u->type].hp);
}

static void FloatText(cairo_t *cr, double cx, double cy, int color, double alpha, const char *text)
{
    PangoLayout *l = MakeText(cr, "Serif Bold 12", text);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    SetColorA(cr, 0x000000, alpha * 0.7);
    cairo_move_to(cr, cx - w / 2.0 + 1, cy - h / 2.0 + 1);
    pango_cairo_show_layout(cr, l);
    SetColorA(cr, color, alpha);
    cairo_move_to(cr, cx - w / 2.0, cy - h / 2.0);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

static void DrawEffects(cairo_t *cr)
{
    gint64 now = g_get_monotonic_time();
    double c = CELL;
    int i, k, textColor;
    for (i = 0; i < g_nfx; i++) {
        const Effect *e = &g_fx[i];
        double p = (now - e->start) / (double)FX_TIME, a, cx, cy;
        if (p < 0) p = 0;
        if (p >= 1) continue;
        a = 1 - p;
        cx = TileX(e->x) + c / 2;
        cy = TileY(e->y) + c / 2;
        textColor = 0xFFFFFF;
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        if (!strcmp(e->kind, "HIT") || !strcmp(e->kind, "SHOT")) {
            SetColorA(cr, !strcmp(e->kind, "SHOT") ? 0xF97316 : 0xEF4444, 0.45 * a);
            Circle(cr, cx, cy, c * (0.25 + 0.3 * p));
            cairo_fill(cr);
            SetColorA(cr, 0xFFFFFF, a);
            cairo_set_line_width(cr, 3);
            cairo_move_to(cr, cx - c * 0.22, cy + c * 0.22);
            cairo_line_to(cr, cx + c * 0.22, cy - c * 0.22);
            cairo_stroke(cr);
            textColor = 0xFFD1C2;
        } else if (!strcmp(e->kind, "DEATH")) {
            SetColorA(cr, 0x1C1209, 0.7 * a);
            cairo_set_line_width(cr, 5);
            cairo_move_to(cr, cx, cy - c * 0.3); cairo_line_to(cr, cx, cy + c * 0.3);
            cairo_move_to(cr, cx - c * 0.18, cy - c * 0.1); cairo_line_to(cr, cx + c * 0.18, cy - c * 0.1);
            cairo_stroke(cr);
        } else if (!strcmp(e->kind, "BOOM")) {
            SetColorA(cr, 0xF97316, 0.8 * a);
            Circle(cr, cx, cy, c * (0.2 + 0.7 * p));
            cairo_fill(cr);
            SetColorA(cr, 0xFDE047, a);
            Circle(cr, cx, cy, c * (0.1 + 0.3 * p));
            cairo_fill(cr);
        } else if (!strcmp(e->kind, "BUILD")) {
            SetColorA(cr, 0xE3B23C, a);
            cairo_set_line_width(cr, 3);
            cairo_save(cr);
            cairo_translate(cr, cx, cy);
            cairo_rotate(cr, p);
            for (k = 0; k < 8; k++) {
                cairo_rotate(cr, G_PI / 4);
                cairo_move_to(cr, c * 0.25, 0);
                cairo_line_to(cr, c * (0.35 + 0.3 * p), 0);
            }
            cairo_restore(cr);
            cairo_stroke(cr);
        } else if (!strcmp(e->kind, "RECRUIT") || !strcmp(e->kind, "CLAIM")) {
            Unit *u = UnitAt(e->x, e->y);
            int o = !strcmp(e->kind, "CLAIM") ? g_own[e->y][e->x] : (u ? u->owner : -1);
            SetColorA(cr, (o == 0 || o == 1) ? PCOL[o] : 0xFFFFFF, a);
            cairo_set_line_width(cr, 4);
            Circle(cr, cx, cy, c * (0.2 + 0.5 * p));
            cairo_stroke(cr);
        }
        if (e->text[0]) FloatText(cr, cx, cy - c * 0.3 - p * c * 0.5, textColor, a, e->text);
    }
}

static gboolean FxTick(gpointer data)
{
    gint64 now = g_get_monotonic_time();
    int i, k = 0;
    (void)data;
    for (i = 0; i < g_nfx; i++)
        if (now - g_fx[i].start < FX_TIME) g_fx[k++] = g_fx[i];
    g_nfx = k;
    gtk_widget_queue_draw(g_board);
    if (g_nfx == 0) {
        g_fxTimer = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void AddEffect(const char *rest)
{
    Effect e;
    int n = 0;
    memset(&e, 0, sizeof(e));
    if (sscanf(rest, "%11s %d %d %n", e.kind, &e.x, &e.y, &n) < 3 || g_nfx == (int)G_N_ELEMENTS(g_fx)) return;
    snprintf(e.text, sizeof(e.text), "%s", rest + n);
    e.start = g_get_monotonic_time();
    g_fx[g_nfx++] = e;
    if (!g_fxTimer) g_fxTimer = g_timeout_add(30, FxTick, NULL);
}

static int SecondsLeft(void)
{
    gint64 left = g_deadline - g_get_monotonic_time();
    return left <= 0 ? 0 : (int)((left + G_USEC_PER_SEC - 1) / G_USEC_PER_SEC);
}

static int Hurry(void)
{
    return MyTurn() && g_deadline > 0 && SecondsLeft() <= 10;
}

static gboolean ClockTick(gpointer data)
{
    (void)data;
    if (g_state != ST_PLAYING) {
        g_clockTimer = 0;
        return G_SOURCE_REMOVE;
    }
    gtk_widget_queue_draw(g_panel);
    if (Hurry()) gtk_widget_queue_draw(g_board);
    return G_SOURCE_CONTINUE;
}

static void StatusText(char *buf, int cap)
{
    Unit *sel = g_selX >= 0 ? UnitAt(g_selX, g_selY) : NULL;
    if (g_state == ST_OVER) {
        if (g_winner >= 0) snprintf(buf, cap, "Game over: %s wins (%s).", PlayerName(g_winner), g_overReason);
        else snprintf(buf, cap, "Game over: nobody wins (%s).", g_overReason);
    } else if (!g_connected) {
        snprintf(buf, cap, "%s", g_haveMap ? "Disconnected from the server." : "Type your name and press Connect.");
    } else if (g_state == ST_LOBBY) {
        snprintf(buf, cap, "Waiting for another player to join…");
    } else if (g_forward) {
        snprintf(buf, cap, "Forward: the computer is playing both kingdoms to the end…");
    } else if (!MyTurn()) {
        snprintf(buf, cap, "%s is playing. Watch the map…", PlayerName(g_turnOf));
    } else if (g_mode == MODE_RECRUIT) {
        snprintf(buf, cap, "Recruit a %s: click a gold province next to your castle or a barracks.", UNIT_NAME[g_modeType]);
    } else if (g_mode == MODE_BUILD) {
        snprintf(buf, cap, "Build a %s: click a gold province.", BUILD_NAME[g_modeType]);
    } else if (g_mode == MODE_CLAIM) {
        snprintf(buf, cap, "Claim land: click a gold province next to your kingdom (%d food).", g_claimFood);
    } else if (sel) {
        snprintf(buf, cap, "%s: click a bright province to march, a red one to attack.", UNIT_NAME[sel->type]);
    } else if (g_actions > 0) {
        snprintf(buf, cap, "Your turn! Every unit can march and attack: click a shield. "
                 "%d order%s left to recruit, build or claim.", g_actions, g_actions == 1 ? "" : "s");
    } else if (UnitsReady() > 0) {
        snprintf(buf, cap, "No orders left, but %d unit%s can still march or attack. Then press End turn.",
                 UnitsReady(), UnitsReady() == 1 ? "" : "s");
    } else {
        snprintf(buf, cap, "Nothing left to do this turn. Press End turn.");
    }
    if (Hurry()) {
        char *tmp = g_strdup_printf("Hurry, %d s left! %s", SecondsLeft(), buf);
        g_strlcpy(buf, tmp, cap);
        g_free(tmp);
    }
}

static const char *RULES =
    "•  Two kingdoms fight for the island. Each starts with an army of 3. Players take turns, "
    "against the clock.\n\n"
    "•  In your turn every unit can march once and attack once. You also get 3 orders: "
    "recruit a unit, build, or claim a free province.\n\n"
    "•  Plains give food, forests wood, hills gold, ruins 2 gold. Farms and mines give more. "
    "Every unit eats 1 food per turn.\n\n"
    "•  Soldiers are cheap, archers shoot from 2 provinces, knights are fast and strong, "
    "catapults smash buildings from 3 provinces. Towers and castles shoot nearby enemies.\n\n"
    "•  Total destruction: destroy the enemy castle and the whole enemy kingdom falls, with all "
    "its units, buildings and land. You also win by holding all 4 ruins, or with the best score "
    "after 10 rounds. Forward » lets the computer finish the game.";

static gboolean OnDrawBoard(GtkWidget *w, cairo_t *cr, gpointer data)
{
    char buf[300];
    int x, y, i, me = (g_myId == 0 || g_myId == 1) ? g_myId : -1;
    int bw = g_W * CELL, bh = g_H * CELL;
    (void)data;

    Rect(cr, 0, 0, gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w), C_BG);
    Text(cr, 18, 14, "Serif Bold 19", C_TEXT, 0, "KINGDOMS IN RUINS");
    StatusText(buf, sizeof(buf));
    TextBox(cr, 18, 52, BOARD_X + bw - 18, Hurry() ? "Sans Bold 10.5" : "Sans 10.5",
            Hurry() ? 0xA3241A : (MyTurn() ? C_TEXT : C_MUTED), 1, buf);

    if (me >= 0 && g_names[me][0]) {
        double right = BOARD_X + bw, tw;
        snprintf(buf, sizeof(buf), "%s of the %s", g_names[me], PCOLNAME[me]);
        tw = TextWidth(cr, "Serif Bold 10.5", buf) + 30;
        RoundPath(cr, right - tw, 14, tw, 28, 6);
        SetColor(cr, PCOL[me]);
        cairo_fill_preserve(cr);
        SetColor(cr, 0xE3C46A);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
        TextMid(cr, right - tw / 2, 28, "Serif Bold 10.5", 0xFFF6DD, buf);
    }

    if (!g_haveMap) {
        RoundBox(cr, BOARD_X, BOARD_Y, bw, bh, C_CARD, C_GOLD, 3);
        Text(cr, BOARD_X + 28, BOARD_Y + 22, "Serif Bold 20", C_TEXT, 0, "How to play");
        TextBox(cr, BOARD_X + 28, BOARD_Y + 66, bw - 56, "Sans 10.5", C_TEXT, 0, RULES);
        return FALSE;
    }

    if (g_baseDirty) BuildBase();
    if (g_ownDirty) BuildOwn();
    {
        static signed char hl[MAXH][MAXW];
        ComputeHighlights(hl);
        if (!g_hlValid || memcmp(hl, g_hl, sizeof(hl)) != 0) {
            memcpy(g_hl, hl, sizeof(hl));
            BuildHighlight();
            g_hlValid = 1;
        }
    }
    cairo_save(cr);
    RoundPath(cr, BOARD_X, BOARD_Y, bw, bh, 10);
    cairo_clip(cr);
    cairo_set_source_surface(cr, g_baseSurf, BOARD_X, BOARD_Y);
    cairo_paint(cr);
    cairo_set_source_surface(cr, g_ownSurf, BOARD_X, BOARD_Y);
    cairo_paint(cr);
    cairo_set_source_surface(cr, g_hlSurf, BOARD_X, BOARD_Y);
    cairo_paint(cr);
    for (i = 0; i < g_nblds; i++)
        if (g_blds[i].type != B_CASTLE) DrawBuilding(cr, &g_blds[i]);
    for (i = 0; i < g_nblds; i++)
        if (g_blds[i].type == B_CASTLE) DrawCastle(cr, &g_blds[i]);
    for (i = 0; i < g_nunits; i++) DrawUnit(cr, &g_units[i]);
    DrawEffects(cr);
    cairo_restore(cr);

    RoundPath(cr, BOARD_X - 4, BOARD_Y - 4, bw + 8, bh + 8, 13);
    SetColor(cr, C_GOLD);
    cairo_set_line_width(cr, 6);
    cairo_stroke(cr);
    RoundPath(cr, BOARD_X - 0.5, BOARD_Y - 0.5, bw + 1, bh + 1, 10);
    SetColor(cr, 0x6B4F1D);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);

    for (x = 0; x < g_W; x++) {
        char s[2] = { (char)('A' + x), 0 };
        Text(cr, TileX(x) + CELL / 2.0, BOARD_Y - 26, "Serif 9", C_MUTED, 1, s);
    }
    for (y = 0; y < g_H; y++) {
        char s[12];
        snprintf(s, sizeof(s), "%d", y + 1);
        TextMid(cr, BOARD_X - 20, TileY(y) + CELL / 2.0, "Serif 9", C_MUTED, s);
    }
    Text(cr, BOARD_X + bw / 2.0, BOARD_Y + bh + 12, "Sans 9", C_MUTED, 1,
         "Left click: select / act   •   Right click: cancel   •   Forests: 2 moves, cover in battle");

    if (g_state == ST_OVER) {
        double cx = BOARD_X + bw / 2.0, cy = BOARD_Y + bh / 2.0;
        int col = (g_winner == 0 || g_winner == 1) ? PCOL[g_winner] : C_MUTED;
        if (g_winner >= 0 && g_winner == g_myId) snprintf(buf, sizeof(buf), "Victory!");
        else if (g_winner >= 0) snprintf(buf, sizeof(buf), "%s wins", PlayerName(g_winner));
        else snprintf(buf, sizeof(buf), "Nobody wins");
        RoundBox(cr, cx - 204, cy - 74, 408, 148, C_CARD, C_GOLD, 6);
        RoundPath(cr, cx - 196, cy - 66, 392, 132, 8);
        SetColor(cr, col);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
        TextMid(cr, cx, cy - 30, "Serif Bold 24", col, buf);
        TextMid(cr, cx, cy + 12, "Serif 11", C_TEXT, g_overReason);
        TextMid(cr, cx, cy + 42, "Sans 9", C_MUTED, "Press “Play again” to join a new game.");
    }
    return FALSE;
}

static void ResIcon(cairo_t *cr, double x, double y, int r)
{
    if (r == GOLD) {
        SetColor(cr, 0xE0A526); Circle(cr, x + 7, y + 8, 7); cairo_fill(cr);
        SetColor(cr, 0x9A6B10); Circle(cr, x + 7, y + 8, 4); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
    } else if (r == WOOD) {
        RoundPath(cr, x, y + 3, 15, 10, 4);
        SetColor(cr, 0x7A4A1E); cairo_fill(cr);
        SetColor(cr, 0xD6A36A); Circle(cr, x + 11, y + 8, 3); cairo_fill(cr);
    } else {
        SetColor(cr, 0xC0392B); Circle(cr, x + 7, y + 9, 6.5); cairo_fill(cr);
        Triangle(cr, x + 7, y + 3, x + 12, y, x + 9, y + 4, 0x3F7F35);
    }
}

static gboolean OnDrawPanel(GtkWidget *w, cairo_t *cr, gpointer data)
{
    char buf[200];
    int p, r, i, me = (g_myId == 0 || g_myId == 1) ? g_myId : -1;
    (void)data;
    Rect(cr, 0, 0, PANEL_W, gtk_widget_get_allocated_height(w), C_BG);

    if (g_state == ST_PLAYING && g_turnOf >= 0) {
        int mine = g_turnOf == me, col = PCOL[g_turnOf & 1];
        RoundBox(cr, 1, 1, PANEL_W - 2, 56, mine ? PLIGHT[g_turnOf & 1] : C_CARD, mine ? col : C_LINE, mine ? 2.5 : 1);
        if (g_forward) snprintf(buf, sizeof(buf), "Computer plays %s", PlayerName(g_turnOf));
        else snprintf(buf, sizeof(buf), mine ? "Your turn" : "%s's turn", PlayerName(g_turnOf));
        Text(cr, 14, 7, "Serif Bold 14", mine ? Dark(col) : C_TEXT, 0, buf);
        {
            int secs = SecondsLeft(), late = secs <= 10 && !g_forward;
            double x, f = g_turnSeconds > 0 ? (double)(g_deadline - g_get_monotonic_time()) /
                                                  (g_turnSeconds * (double)G_USEC_PER_SEC) : 0;
            snprintf(buf, sizeof(buf), "Round %d of %d   •   ", g_round, g_maxRounds);
            Text(cr, 14, 30, "Sans 10", C_MUTED, 0, buf);
            x = 14 + TextWidth(cr, "Sans 10", buf);
            if (g_forward) {
                snprintf(buf, sizeof(buf), "fast-forward »");
                f = 1;
            } else {
                snprintf(buf, sizeof(buf), "%d s left", secs);
            }
            Text(cr, x, 30, late || g_forward ? "Sans Bold 10" : "Sans 10", late ? 0xA3241A : C_TEXT, 0, buf);
            f = CLAMP(f, 0, 1);
            Rect(cr, 14, 49, PANEL_W - 28, 3, 0xE4D8BC);
            Rect(cr, 14, 49, (PANEL_W - 28) * f, 3, late ? 0xC0392B : 0xE0A526);
        }
        Text(cr, PANEL_W - 14, 9, "Sans 9", C_MUTED, 2, "orders");
        for (i = 0; i < g_maxActions; i++) {
            double cx = PANEL_W - 22 - i * 20;
            Circle(cr, cx, 38, 7);
            SetColor(cr, i < g_actions ? 0xE0A526 : 0xE4D8BC);
            cairo_fill_preserve(cr);
            SetColor(cr, i < g_actions ? 0x9A6B10 : 0xCDB98F);
            cairo_set_line_width(cr, 1.2);
            cairo_stroke(cr);
        }
    } else {
        RoundBox(cr, 1, 1, PANEL_W - 2, 56, C_CARD, C_LINE, 1);
        Text(cr, 14, 7, "Serif Bold 14", C_TEXT, 0, g_state == ST_OVER ? "Game over" :
             (g_state == ST_LOBBY ? "In the lobby" : "Not connected"));
        snprintf(buf, sizeof(buf), g_state == ST_LOBBY ? "%d of 2 players are here" : " ", g_joined);
        Text(cr, 14, 32, "Sans 10", C_MUTED, 0, buf);
    }

    for (p = 0; p < 2; p++) {
        double x0 = p * (PANEL_W / 2.0 + 4), wcard = PANEL_W / 2.0 - 4;
        RoundBox(cr, x0 + 1, 65, wcard - 2, 106, C_CARD, p == me ? PCOL[p] : C_LINE, p == me ? 2.5 : 1);
        if (p == 0) Star(cr, x0 + 19, 81, 7, PCOL[0], Dark(PCOL[0]));
        else Crown(cr, x0 + 19, 82, 14, PCOL[1], Dark(PCOL[1]));
        snprintf(buf, sizeof(buf), "%s%s", g_names[p][0] ? g_names[p] : (p ? "Red" : "Blue"), p == me ? " (you)" : "");
        TextBox(cr, x0 + 32, 72, wcard - 42, p == me ? "Serif Bold 11" : "Serif 11", C_TEXT, 1, buf);
        for (r = 0; r < 3; r++) {
            double rx = x0 + 12 + r * 56;
            ResIcon(cr, rx, 96, r);
            snprintf(buf, sizeof(buf), "%d", g_res[p][r]);
            Text(cr, rx + 19, 95, "Sans Bold 10.5", C_TEXT, 0, buf);
        }
        {
            int full = g_bt[B_CASTLE].hp > 0 ? g_bt[B_CASTLE].hp : 12;
            int hp = g_state == ST_PLAYING || g_state == ST_OVER ? CastleHp(p) : full;
            double bwid = wcard - 26, f = CLAMP((double)hp / full, 0, 1);
            int col = f > 0.5 ? 0x4E8A3A : (f > 0.25 ? 0xE0A526 : 0xC0392B);
            if (hp > 0) snprintf(buf, sizeof(buf), "Castle %d / %d", hp, full);
            else snprintf(buf, sizeof(buf), "Castle destroyed!");
            Text(cr, x0 + 12, 116, "Sans Bold 10", hp > 0 ? C_TEXT : 0xA3241A, 0, buf);
            RoundPath(cr, x0 + 12, 135, bwid, 7, 3.5);
            SetColor(cr, 0xE4D8BC);
            cairo_fill(cr);
            if (f > 0) {
                RoundPath(cr, x0 + 12, 135, MAX(7, bwid * f), 7, 3.5);
                SetColor(cr, col);
                cairo_fill(cr);
            }
        }
        snprintf(buf, sizeof(buf), "Ruins %d/%d", g_ruins[p], g_ruinsToWin);
        Text(cr, x0 + 12, 146, "Sans 10", g_ruins[p] >= g_ruinsToWin - 1 ? 0xA0521A : C_MUTED, 0, buf);
        snprintf(buf, sizeof(buf), "Score %d", g_score[p]);
        Text(cr, x0 + wcard - 14, 146, "Sans 10", C_MUTED, 2, buf);
    }
    return FALSE;
}

static void SetActive(GtkWidget *b, int on)
{
    GtkStyleContext *s = gtk_widget_get_style_context(b);
    if (on) gtk_style_context_add_class(s, "suggested-action");
    else gtk_style_context_remove_class(s, "suggested-action");
}

static void UpdateControls(void)
{
    int i, can = CanAct();
    char label[64], cost[32], title[128];
    gtk_widget_set_sensitive(g_entryName, !g_connected);
    gtk_widget_set_sensitive(g_entryHost, !g_connected);
    gtk_widget_set_sensitive(g_btnConnect, !g_connected);
    gtk_button_set_label(GTK_BUTTON(g_btnConnect), g_connected ? "Connected" : (g_haveMap ? "Play again" : "Connect"));
    for (i = 0; i < NUT; i++) {
        CostText(g_ut[i].cost, cost, sizeof(cost));
        snprintf(label, sizeof(label), "%s\n%s", UNIT_NAME[i], g_ut[i].hp ? cost : "");
        gtk_button_set_label(GTK_BUTTON(g_btnUnit[i]), label);
        gtk_widget_set_sensitive(g_btnUnit[i], can && Afford(g_ut[i].cost));
        SetActive(g_btnUnit[i], g_mode == MODE_RECRUIT && g_modeType == i);
    }
    for (i = 0; i < NBT - 1; i++) {
        CostText(g_bt[i].cost, cost, sizeof(cost));
        snprintf(label, sizeof(label), "%s\n%s", BUILD_NAME[i], g_bt[i].hp ? cost : "");
        gtk_button_set_label(GTK_BUTTON(g_btnBuild[i]), label);
        gtk_widget_set_sensitive(g_btnBuild[i], can && Afford(g_bt[i].cost));
        SetActive(g_btnBuild[i], g_mode == MODE_BUILD && g_modeType == i);
    }
    snprintf(label, sizeof(label), "Claim land (%d food)", g_claimFood);
    gtk_button_set_label(GTK_BUTTON(g_btnClaim), label);
    gtk_widget_set_sensitive(g_btnClaim, can && g_myId >= 0 && g_res[g_myId][FOOD] >= g_claimFood);
    SetActive(g_btnClaim, g_mode == MODE_CLAIM);
    gtk_widget_set_sensitive(g_btnEnd, MyTurn());
    gtk_widget_set_sensitive(g_btnForward, g_connected && g_state == ST_PLAYING && !g_forward);
    gtk_widget_set_sensitive(g_entryChat, g_connected);
    gtk_widget_set_sensitive(g_btnSend, g_connected);

    if (g_myId >= 0 && g_myId < 2 && g_names[g_myId][0])
        snprintf(title, sizeof(title), "Kingdoms in Ruins — %s (%s)", g_names[g_myId], PCOLNAME[g_myId]);
    else
        snprintf(title, sizeof(title), "Kingdoms in Ruins");
    gtk_window_set_title(GTK_WINDOW(g_win), title);
}

static void Refresh(void)
{
    gtk_widget_queue_draw(g_board);
    gtk_widget_queue_draw(g_panel);
    UpdateControls();
}

static void ResetGame(void)
{
    g_state = ST_LOBBY;
    g_myId = -1;
    g_nplayers = g_joined = 0;
    g_haveMap = 0;
    g_nunits = g_nblds = 0;
    g_turnOf = -1;
    g_round = g_actions = 0;
    g_winner = -1;
    g_overReason[0] = 0;
    g_mode = MODE_NONE;
    g_selX = g_selY = -1;
    g_nfx = 0;
    g_deadline = 0;
    g_forward = 0;
    g_baseDirty = g_ownDirty = 1;
    g_hlValid = 0;
    memset(g_names, 0, sizeof(g_names));
    memset(g_res, 0, sizeof(g_res));
    memset(g_score, 0, sizeof(g_score));
    memset(g_ruins, 0, sizeof(g_ruins));
}

static int FindName(const char **list, int n, const char *name)
{
    int i;
    for (i = 0; i < n; i++)
        if (strcmp(list[i], name) == 0) return i;
    return -1;
}

static void HandleLine(char *line)
{
    char *rest = strchr(line, ' ');
    char *tok;
    int i, x, y;

    if (rest) *rest++ = 0;
    else rest = line + strlen(line);

    if (strcmp(line, "WELCOME") == 0) {
        g_myId = atoi(rest);
    } else if (strcmp(line, "PLAYERS") == 0) {
        tok = strtok(rest, " ");
        g_nplayers = tok ? atoi(tok) : 0;
        memset(g_names, 0, sizeof(g_names));
        for (i = 0; i < g_nplayers && i < 2 && (tok = strtok(NULL, " ")) != NULL; i++)
            snprintf(g_names[i], sizeof(g_names[i]), "%s", tok);
    } else if (strcmp(line, "LOBBY") == 0) {
        g_joined = atoi(rest);
    } else if (strcmp(line, "START") == 0) {
        int w, h;
        if (sscanf(rest, "%d %d %d %d %d %d %d", &w, &h, &g_maxRounds, &g_maxActions, &g_ruinsToWin,
                   &g_scoreToWin, &g_turnSeconds) >= 5 && w > 0 && w <= MAXW && h > 0 && h <= MAXH) {
            g_W = w;
            g_H = h;
        }
        g_state = ST_PLAYING;
        if (g_myId == 0 || g_myId == 1)
            AddLog("bold", "The war begins! You rule the %s kingdom. Your castle is in the %s corner.",
                   PCOLNAME[g_myId], g_myId == 0 ? "top-left" : "bottom-right");
    } else if (strcmp(line, "MAP") == 0) {
        tok = strtok(rest, " ");
        for (y = 0; y < g_H && tok; y++, tok = strtok(NULL, " ")) {
            int l = (int)strlen(tok);
            for (x = 0; x < g_W; x++) {
                g_terrain[y][x] = x < l ? tok[x] : '~';
                g_own[y][x] = -1;
            }
        }
        g_haveMap = 1;
        g_baseDirty = g_ownDirty = 1;
    } else if (strcmp(line, "UNITTYPE") == 0) {
        char name[32];
        UnitType t;
        if (sscanf(rest, "%31s %d %d %d %d %d %d %d", name, &t.cost[GOLD], &t.cost[WOOD], &t.cost[FOOD],
                   &t.hp, &t.atk, &t.range, &t.move) == 8 && (i = FindName(UNIT_ID, NUT, name)) >= 0)
            g_ut[i] = t;
    } else if (strcmp(line, "BUILDTYPE") == 0) {
        char name[32];
        BuildType t;
        if (sscanf(rest, "%31s %d %d %d %d %7s %d %d %d", name, &t.cost[GOLD], &t.cost[WOOD], &t.cost[FOOD],
                   &t.hp, t.terrain, &t.income[GOLD], &t.income[WOOD], &t.income[FOOD]) == 9 &&
            (i = FindName(BUILD_ID, NBT, name)) >= 0)
            g_bt[i] = t;
    } else if (strcmp(line, "CLAIMCOST") == 0) {
        g_claimFood = atoi(rest);
    } else if (strcmp(line, "RES") == 0) {
        int p, gd, wd, fd, sc, ru;
        if (sscanf(rest, "%d %d %d %d %d %d", &p, &gd, &wd, &fd, &sc, &ru) == 6 && (p == 0 || p == 1)) {
            g_res[p][GOLD] = gd; g_res[p][WOOD] = wd; g_res[p][FOOD] = fd;
            g_score[p] = sc;
            g_ruins[p] = ru;
        }
    } else if (strcmp(line, "OWN") == 0) {
        int l = (int)strlen(rest);
        for (i = 0; i < g_W * g_H && i < l; i++)
            g_own[i / g_W][i % g_W] = rest[i] == '0' ? 0 : (rest[i] == '1' ? 1 : -1);
        g_ownDirty = 1;
    } else if (strcmp(line, "BUILDINGS") == 0) {
        g_nblds = 0;
        for (tok = strtok(rest, " "); tok && g_nblds < MAXUNITS; tok = strtok(NULL, " ")) {
            char name[32];
            Building b;
            if (sscanf(tok, "%31[^:]:%d:%d:%d:%d", name, &b.x, &b.y, &b.owner, &b.hp) == 5 &&
                (b.type = FindName(BUILD_ID, NBT, name)) >= 0)
                g_blds[g_nblds++] = b;
        }
    } else if (strcmp(line, "UNITS") == 0) {
        g_nunits = 0;
        for (tok = strtok(rest, " "); tok && g_nunits < MAXUNITS; tok = strtok(NULL, " ")) {
            char name[32];
            Unit u;
            if (sscanf(tok, "%31[^:]:%d:%d:%d:%d:%d:%d", name, &u.x, &u.y, &u.owner, &u.hp, &u.canMove,
                       &u.canAttack) == 7 && (u.type = FindName(UNIT_ID, NUT, name)) >= 0)
                g_units[g_nunits++] = u;
        }
        if (g_selX >= 0) {
            Unit *s = UnitAt(g_selX, g_selY);
            if (!s || s->owner != g_myId) g_selX = g_selY = -1;
        }
    } else if (strcmp(line, "TURN") == 0) {
        int who, rnd, acts, secs;
        int n = sscanf(rest, "%d %d %d %d", &who, &rnd, &acts, &secs);
        if (n == 4) {
            g_deadline = g_get_monotonic_time() + (gint64)secs * G_USEC_PER_SEC;
            if (!g_clockTimer) g_clockTimer = g_timeout_add(250, ClockTick, NULL);
        }
        if (n >= 3) {
            if (who != g_turnOf) {
                g_mode = MODE_NONE;
                g_selX = g_selY = -1;
                if (who == g_myId) AddLog("turn", "——  Your turn, round %d  ——", rnd);
            }
            g_turnOf = who;
            g_round = rnd;
            g_actions = acts;
            if (acts <= 0) g_mode = MODE_NONE;
        }
    } else if (strcmp(line, "FORWARD") == 0) {
        g_forward = 1;
        g_mode = MODE_NONE;
        g_selX = g_selY = -1;
    } else if (strcmp(line, "LOG") == 0) {
        AddLog(strstr(rest, "ruins") ? "gold" : NULL, "%s", rest);
    } else if (strcmp(line, "FX") == 0) {
        AddEffect(rest);
    } else if (strcmp(line, "CHAT") == 0) {
        int id = atoi(rest);
        char *msg = strchr(rest, ' ');
        LogNewLine();
        LogPart(id == 1 ? "p1" : "p0", PlayerName(id));
        LogPart(NULL, ": ");
        LogPart(NULL, msg ? msg + 1 : "");
        LogScroll();
        printf("%s: %s\n", PlayerName(id), msg ? msg + 1 : "");
        fflush(stdout);
    } else if (strcmp(line, "ERROR") == 0) {
        AddLog("error", "%s", rest);
    } else if (strcmp(line, "GAMEOVER") == 0) {
        char *msg = strchr(rest, ' ');
        g_winner = atoi(rest);
        snprintf(g_overReason, sizeof(g_overReason), "%s", msg ? msg + 1 : "");
        g_state = ST_OVER;
        g_mode = MODE_NONE;
        g_selX = g_selY = -1;
        if (g_winner >= 0 && g_winner == g_myId) AddLog("bold", "You won! (%s)", g_overReason);
        else if (g_winner >= 0) AddLog("bold", "%s won the game (%s).", PlayerName(g_winner), g_overReason);
        else AddLog("bold", "Game over: nobody wins (%s).", g_overReason);
    }
}

static void Disconnected(void)
{
    if (g_watch) {
        g_source_remove(g_watch);
        g_watch = 0;
    }
    if (g_sock >= 0) CLOSE_SOCKET(g_sock);
    g_sock = -1;
    g_connected = 0;
    if (g_state != ST_OVER) {
        AddLog("error", "Disconnected from the server.");
        g_state = ST_OFFLINE;
    }
    g_mode = MODE_NONE;
    g_selX = g_selY = -1;
    Refresh();
}

static gboolean OnSocket(gint fd, GIOCondition cond, gpointer data)
{
    int n, start = 0, i;
    (void)cond;
    (void)data;
    n = recv(fd, g_rbuf + g_rlen, sizeof(g_rbuf) - 1 - g_rlen, 0);
#ifdef _WIN32
    if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) return G_SOURCE_CONTINUE;
#endif
    if (n <= 0) {
        g_watch = 0;
        Disconnected();
        return G_SOURCE_REMOVE;
    }
    g_rlen += n;
    for (i = 0; i < g_rlen; i++) {
        if (g_rbuf[i] == '\n') {
            g_rbuf[i] = 0;
            if (i > start && g_rbuf[i - 1] == '\r') g_rbuf[i - 1] = 0;
            HandleLine(g_rbuf + start);
            start = i + 1;
        }
    }
    memmove(g_rbuf, g_rbuf + start, g_rlen - start);
    g_rlen -= start;
    if (g_rlen >= (int)sizeof(g_rbuf) - 1) g_rlen = 0;
    Refresh();
    return G_SOURCE_CONTINUE;
}

#ifdef _WIN32
static gboolean OnSocketWin(GIOChannel *ch, GIOCondition cond, gpointer data)
{
    (void)ch;
    return OnSocket(g_sock, cond, data);
}
#endif

static void DoConnect(void)
{
    const char *name = gtk_entry_get_text(GTK_ENTRY(g_entryName));
    const char *typed = gtk_entry_get_text(GTK_ENTRY(g_entryHost));
    char host[128], gateway[64];

    if (g_connected) return;
    if (!name[0]) name = "Player";
    if (typed[0]) {
        snprintf(host, sizeof(host), "%s", typed);
        g_sock = Connect(host);
    } else {
        snprintf(host, sizeof(host), "127.0.0.1");
        g_sock = Connect(host);
        if (g_sock < 0 && Discover(gateway, sizeof(gateway))) {
            snprintf(host, sizeof(host), "%s", gateway);
            g_sock = Connect(host);
        }
        if (g_sock < 0 && DefaultGateway(gateway, sizeof(gateway))) {
            snprintf(host, sizeof(host), "%s", gateway);
            g_sock = Connect(host);
        }
    }
    if (g_sock < 0) {
        AddLog("error", typed[0] ? "Could not connect to %s (port %d). Is the server running, and is the IP right?"
                                 : "Could not find a server%.0s (port %d). Is it running? If it is, type the IP "
                                   "shown in the server's window in the second box and press Connect.",
               host, PORT);
        return;
    }
    g_connected = 1;
    g_rlen = 0;
    ResetGame();
    gtk_text_buffer_set_text(g_logBuf, "", -1);
    AddLog(NULL, "Connected to %s on port %d.", host, PORT);
#ifdef _WIN32
    {
        GIOChannel *ch = g_io_channel_win32_new_socket(g_sock);
        g_watch = g_io_add_watch(ch, G_IO_IN | G_IO_HUP | G_IO_ERR, OnSocketWin, NULL);
        g_io_channel_unref(ch);
    }
#else
    g_watch = g_unix_fd_add(g_sock, G_IO_IN | G_IO_HUP | G_IO_ERR, OnSocket, NULL);
#endif
    SendLine("JOIN %s", name);
    Refresh();
}

static void DoChat(void)
{
    const char *text = gtk_entry_get_text(GTK_ENTRY(g_entryChat));
    char msg[256];
    int i;
    if (!g_connected || !text[0]) return;
    snprintf(msg, sizeof(msg), "%s", text);
    for (i = 0; msg[i]; i++)
        if (msg[i] == '\n' || msg[i] == '\r') msg[i] = ' ';
    SendLine("CHAT %s", msg);
    gtk_entry_set_text(GTK_ENTRY(g_entryChat), "");
}

static void OnTileClick(int x, int y)
{
    Unit *u = UnitAt(x, y), *sel = g_selX >= 0 ? UnitAt(g_selX, g_selY) : NULL;

    if (g_mode != MODE_NONE) {
        if (!ModeTargetOk(x, y)) {
            AddLog("error", g_mode == MODE_RECRUIT ? "Pick a free province of yours next to your castle or a barracks."
                          : g_mode == MODE_BUILD ? "Pick a gold province: your land, the right terrain, no building yet."
                                                 : "Pick a gold province: free land touching your kingdom.");
            return;
        }
        if (g_mode == MODE_RECRUIT) SendLine("RECRUIT %s %d %d", UNIT_ID[g_modeType], x, y);
        else if (g_mode == MODE_BUILD) SendLine("BUILD %s %d %d", BUILD_ID[g_modeType], x, y);
        else SendLine("CLAIM %d %d", x, y);
        g_mode = MODE_NONE;
        return;
    }
    if (sel) {
        static int cost[MAXH][MAXW];
        if (CanHit(sel, x, y)) {
            SendLine("ATTACK %d %d %d %d", g_selX, g_selY, x, y);
            return;
        }
        if (sel->canMove) {
            Reachable(sel, cost);
            if (cost[y][x] < 99) {
                SendLine("MOVE %d %d %d %d", g_selX, g_selY, x, y);
                g_selX = x;
                g_selY = y;
                return;
            }
        }
    }
    if (u && u->owner == g_myId && !(x == g_selX && y == g_selY)) {
        g_selX = x;
        g_selY = y;
    } else {
        g_selX = g_selY = -1;
    }
}

static gboolean OnBoardClick(GtkWidget *w, GdkEventButton *ev, gpointer data)
{
    int px = (int)(ev->x - BOARD_X), py = (int)(ev->y - BOARD_Y), t;
    (void)w;
    (void)data;
    if (ev->type != GDK_BUTTON_PRESS) return FALSE;
    if (ev->button == 3 || !g_haveMap || g_baseDirty || px < 0 || py < 0 || px >= g_W * CELL ||
        py >= g_H * CELL || !MyTurn()) {
        g_mode = MODE_NONE;
        g_selX = g_selY = -1;
    } else {
        t = g_tileOf[py][px];
        OnTileClick(t % g_W, t / g_W);
    }
    Refresh();
    return TRUE;
}

static void StartMode(int mode, int type)
{
    if (!CanAct()) return;
    if (g_mode == mode && g_modeType == type) {
        g_mode = MODE_NONE;
    } else {
        g_mode = mode;
        g_modeType = type;
        g_selX = g_selY = -1;
    }
}

static void OnButton(GtkWidget *b, gpointer data)
{
    int i;
    (void)data;
    for (i = 0; i < NUT; i++)
        if (b == g_btnUnit[i]) StartMode(MODE_RECRUIT, i);
    for (i = 0; i < NBT - 1; i++)
        if (b == g_btnBuild[i]) StartMode(MODE_BUILD, i);
    if (b == g_btnClaim) StartMode(MODE_CLAIM, 0);
    if (b == g_btnEnd && MyTurn()) {
        g_mode = MODE_NONE;
        g_selX = g_selY = -1;
        SendLine("END");
    }
    if (b == g_btnForward && g_connected && g_state == ST_PLAYING && !g_forward) {
        g_mode = MODE_NONE;
        g_selX = g_selY = -1;
        SendLine("FORWARD");
    }
    if (b == g_btnConnect || b == g_entryName || b == g_entryHost) DoConnect();
    if (b == g_btnSend || b == g_entryChat) DoChat();
    Refresh();
}

static void OnQuit(GtkWidget *w, gpointer data)
{
    (void)w;
    (void)data;
    if (g_connected) {
        SendLine("QUIT");
        CLOSE_SOCKET(g_sock);
        g_connected = 0;
    }
    gtk_main_quit();
}

#ifndef _WIN32
static gboolean OnCtrlC(gpointer data)
{
    (void)data;
    printf("\nClosing the client.\n");
    OnQuit(NULL, NULL);
    return G_SOURCE_REMOVE;
}
#endif

static gboolean AutoConnect(gpointer data)
{
    (void)data;
    DoConnect();
    return G_SOURCE_REMOVE;
}

static GtkWidget *Button(const char *label, const char *tip)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    g_signal_connect(b, "clicked", G_CALLBACK(OnButton), NULL);
    if (tip) gtk_widget_set_tooltip_text(b, tip);
    return b;
}

static GtkWidget *Heading(const char *markup)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_widget_set_halign(l, GTK_ALIGN_START);
    return l;
}

static const char *THEME_CSS =
    "window { background-color: #EFE4CC; }"
    "label { color: #3B2A1A; }"
    "button { background-image: none; background-color: #F7ECD3; border: 1px solid #B08D57;"
    "         color: #3B2A1A; box-shadow: none; text-shadow: none; }"
    "button label { font-size: 9.5pt; color: #3B2A1A; }"
    "button:hover { background-color: #FCF5E5; }"
    "button:disabled { background-color: #EDE3CC; border-color: #D6C6A2; }"
    "button:disabled label { color: #A99878; }"
    "button.suggested-action { background-color: #7A4E1D; border-color: #4E3010; }"
    "button.suggested-action label { color: #FFF6E0; }"
    "button.suggested-action:hover { background-color: #8E5E27; }"
    "button.suggested-action:disabled { background-color: #CDB894; border-color: #CDB894; }"
    "button.suggested-action:disabled label { color: #F6EEDC; }"
    "entry { background-color: #FFFBF1; color: #3B2A1A; border-color: #B08D57; }"
    "textview text { background-color: #FFFBF1; color: #3B2A1A; }"
    "scrolledwindow { border-color: #B08D57; }";

static void BuildWindow(void)
{
    static const char *UNIT_TIP[NUT] = {
        "Soldier: cheap and solid. Attacks the province next to it.",
        "Archer: shoots from 2 provinces away, out of reach of melee units.",
        "Knight: strong, tough and marches 5 provinces.",
        "Catapult: slow, but hits from 3 provinces and does triple damage to buildings and castles."
    };
    static const char *BUILD_TIP[NBT - 1] = {
        "Farm: on plains. Gives extra food every turn.",
        "Mine: on hills. Gives extra gold every turn.",
        "Tower: shoots the weakest enemy unit within 2 provinces at the start of each of your turns.",
        "Barracks: you can recruit new units next to it, not only next to your castle."
    };
    GtkWidget *root, *right, *row, *scroll;
    GtkTextIter end;
    GtkCssProvider *css = gtk_css_provider_new();
    int i;

    gtk_css_provider_load_from_data(css, THEME_CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    g_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_win), "Kingdoms in Ruins");
    gtk_window_set_resizable(GTK_WINDOW(g_win), FALSE);
    g_signal_connect(g_win, "destroy", G_CALLBACK(OnQuit), NULL);

    root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_container_add(GTK_CONTAINER(g_win), root);

    g_board = gtk_drawing_area_new();
    gtk_widget_set_size_request(g_board, BOARD_X + 14 * CELL + 14, BOARD_Y + 10 * CELL + 36);
    gtk_widget_add_events(g_board, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(g_board, "draw", G_CALLBACK(OnDrawBoard), NULL);
    g_signal_connect(g_board, "button-press-event", G_CALLBACK(OnBoardClick), NULL);
    gtk_box_pack_start(GTK_BOX(root), g_board, FALSE, FALSE, 0);

    right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_size_request(right, PANEL_W, -1);
    gtk_widget_set_margin_top(right, 14);
    gtk_widget_set_margin_bottom(right, 14);
    gtk_widget_set_margin_end(right, 16);
    gtk_box_pack_start(GTK_BOX(root), right, FALSE, FALSE, 0);

    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_entryName = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_entryName), "Your name");
    gtk_entry_set_max_length(GTK_ENTRY(g_entryName), 12);
    gtk_entry_set_width_chars(GTK_ENTRY(g_entryName), 10);
    g_signal_connect(g_entryName, "activate", G_CALLBACK(OnButton), NULL);
    g_entryHost = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_entryHost), "Server IP (auto)");
    gtk_entry_set_width_chars(GTK_ENTRY(g_entryHost), 12);
    g_signal_connect(g_entryHost, "activate", G_CALLBACK(OnButton), NULL);
    g_btnConnect = Button("Connect", NULL);
    gtk_widget_set_size_request(g_btnConnect, 104, -1);
    gtk_box_pack_start(GTK_BOX(row), g_entryName, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), g_entryHost, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), g_btnConnect, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), row, FALSE, FALSE, 0);

    g_panel = gtk_drawing_area_new();
    gtk_widget_set_size_request(g_panel, PANEL_W, 174);
    g_signal_connect(g_panel, "draw", G_CALLBACK(OnDrawPanel), NULL);
    gtk_box_pack_start(GTK_BOX(right), g_panel, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(right), Heading("<b>Recruit</b>  <small>next to your castle or a barracks</small>"),
                       FALSE, FALSE, 0);
    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
    for (i = 0; i < NUT; i++) {
        g_btnUnit[i] = Button(UNIT_NAME[i], UNIT_TIP[i]);
        gtk_box_pack_start(GTK_BOX(row), g_btnUnit[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(right), row, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(right), Heading("<b>Build</b>  <small>on your own land</small>"), FALSE, FALSE, 0);
    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
    for (i = 0; i < NBT - 1; i++) {
        g_btnBuild[i] = Button(BUILD_NAME[i], BUILD_TIP[i]);
        gtk_box_pack_start(GTK_BOX(row), g_btnBuild[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(right), row, FALSE, FALSE, 0);

    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_btnClaim = Button("Claim land", "Take a free province that touches your kingdom.");
    g_btnEnd = Button("End turn", "Give the turn to the other player.");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_btnEnd), "suggested-action");
    g_btnForward = Button("Forward »", "Jump to the end: the computer plays both kingdoms quickly until somebody wins.");
    gtk_box_pack_start(GTK_BOX(row), g_btnClaim, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), g_btnEnd, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), g_btnForward, FALSE, FALSE, 0);
    gtk_widget_set_margin_top(row, 4);
    gtk_box_pack_start(GTK_BOX(right), row, FALSE, FALSE, 0);

    g_logView = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(g_logView), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(g_logView), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g_logView), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(g_logView), 6);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(g_logView), 6);
    g_logBuf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_logView));
    gtk_text_buffer_create_tag(g_logBuf, "muted", "foreground", "#7A6248", NULL);
    gtk_text_buffer_create_tag(g_logBuf, "error", "foreground", "#A3241A", NULL);
    gtk_text_buffer_create_tag(g_logBuf, "bold", "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_create_tag(g_logBuf, "gold", "foreground", "#9A5B12", NULL);
    gtk_text_buffer_create_tag(g_logBuf, "turn", "foreground", "#5B3A1E", "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_create_tag(g_logBuf, "p0", "foreground", "#2B5DB8", "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_create_tag(g_logBuf, "p1", "foreground", "#B3261E", "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_get_end_iter(g_logBuf, &end);
    g_logEnd = gtk_text_buffer_create_mark(g_logBuf, "end", &end, FALSE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_widget_set_size_request(scroll, PANEL_W, 110);
    gtk_container_add(GTK_CONTAINER(scroll), g_logView);
    gtk_widget_set_margin_top(scroll, 4);
    gtk_box_pack_start(GTK_BOX(right), scroll, TRUE, TRUE, 0);

    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_entryChat = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_entryChat), "Send a message to the other ruler…");
    gtk_entry_set_max_length(GTK_ENTRY(g_entryChat), 200);
    g_signal_connect(g_entryChat, "activate", G_CALLBACK(OnButton), NULL);
    g_btnSend = Button("Send", NULL);
    gtk_box_pack_start(GTK_BOX(row), g_entryChat, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), g_btnSend, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), row, FALSE, FALSE, 0);

    AddLog(NULL, "Welcome to Kingdoms in Ruins! Type your name and press Connect.");
    AddLog("muted", "Leave the server IP empty to find a server on this computer or on Windows.");
    UpdateControls();
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    gtk_init(&argc, &argv);
#ifndef _WIN32
    g_unix_signal_add(SIGINT, OnCtrlC, NULL);
    g_unix_signal_add(SIGTERM, OnCtrlC, NULL);
    printf("Kingdoms in Ruins client is running. Close the window or press Ctrl+C here to stop it.\n");
    fflush(stdout);
#endif
    BuildWindow();
    if (argc >= 2) {
        gtk_entry_set_text(GTK_ENTRY(g_entryName), argv[1]);
        if (argc >= 3) gtk_entry_set_text(GTK_ENTRY(g_entryHost), argv[2]);
        g_idle_add(AutoConnect, NULL);
    }
    gtk_widget_show_all(g_win);
    gtk_main();
    return 0;
}