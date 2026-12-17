// AgeOfCalamityRecomp live monitor: who plays right now, read from server/census (GET /v1/census with the key in
// monitor_key.txt next to this program). Built by tools/make_monitor.py into build/monitor. Win32 + GDI+ only.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <winhttp.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace Gdiplus;

constexpr wchar_t kHost[] = L"ageofcalamity-census.save-sync.workers.dev";
constexpr wchar_t kPath[] = L"/v1/census";
constexpr UINT kReport = WM_APP + 1;
constexpr UINT_PTR kFetchTimer = 1, kFrameTimer = 2;
constexpr UINT kRefreshMs = 15000;
constexpr double kTweenMs = 900;

// ---- palette: night sky, Sheikah blue and the gold of the title
const Color kSkyTop(255, 9, 13, 26), kSkyBottom(255, 14, 22, 40);
const Color kCard(235, 18, 27, 46), kCardTop(235, 24, 36, 60), kEdge(255, 40, 58, 88), kEdgeHi(255, 64, 92, 136);
const Color kText(255, 236, 241, 250), kMuted(255, 150, 166, 192), kFaint(255, 92, 108, 136);
const Color kCyan(255, 64, 214, 255), kGold(255, 236, 190, 96), kGreen(255, 88, 224, 150), kRed(255, 255, 96, 110);
const Color kAmber(255, 255, 178, 72), kViolet(255, 170, 132, 255), kPink(255, 255, 120, 190), kOrange(255, 255, 140, 80);
const Color kSeries[] = {kCyan, kGold, kViolet, kGreen, kPink, kOrange, kAmber, kRed};

Color alpha(const Color& c, BYTE a) { return Color(a, c.GetR(), c.GetG(), c.GetB()); }

// ---- a small JSON reader (the census answer only)
struct Json {
    enum class Kind { Null, Number, Text, List, Object } kind = Kind::Null;
    double number = 0;
    std::string text;
    std::vector<Json> list;
    std::vector<std::string> keys;   // an object: keys[i] names values[i]
    std::vector<Json> values;
    const Json* get(const char* key) const;
};

const Json* Json::get(const char* key) const {
    for (size_t i = 0; i < keys.size(); i++)
        if (keys[i] == key) return &values[i];
    return nullptr;
}

struct Parser {
    const std::string& s;
    size_t i = 0;
    void space() {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) i++;
    }
    bool parse(Json& out) {
        space();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{' || c == '[') {
            bool object = c == '{';
            char close = object ? '}' : ']';
            out.kind = object ? Json::Kind::Object : Json::Kind::List;
            i++;
            space();
            if (i < s.size() && s[i] == close) return ++i, true;
            while (true) {
                Json key;
                if (object) {
                    if (!parse(key) || key.kind != Json::Kind::Text) return false;
                    space();
                    if (i >= s.size() || s[i++] != ':') return false;
                }
                Json value;
                if (!parse(value)) return false;
                if (object) out.keys.push_back(key.text), out.values.push_back(std::move(value));
                else out.list.push_back(std::move(value));
                space();
                if (i < s.size() && s[i] == ',') {
                    i++;
                    continue;
                }
                return i < s.size() && s[i++] == close;
            }
        }
        if (c == '"') {
            out.kind = Json::Kind::Text;
            i++;
            while (i < s.size() && s[i] != '"') {
                if (s[i] == '\\' && i + 1 < s.size()) i++;
                out.text.push_back(s[i++]);
            }
            return i < s.size() && s[i++] == '"';
        }
        if (c == 'n' || c == 't' || c == 'f') {
            while (i < s.size() && std::isalpha(static_cast<unsigned char>(s[i]))) i++;
            out.kind = c == 'n' ? Json::Kind::Null : Json::Kind::Number;
            out.number = c == 't';
            return true;
        }
        char* end = nullptr;
        out.number = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) return false;
        out.kind = Json::Kind::Number;
        i = static_cast<size_t>(end - s.c_str());
        return true;
    }
};

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

double number(const Json* v) { return v && v->kind == Json::Kind::Number ? v->number : 0; }

// ---- the census
struct Session {
    std::wstring country, system, version, resolution;
    int fps = 0, scale = 0, minutes = 0;
};

using Counts = std::vector<std::pair<std::wstring, int>>;

struct Census {
    int players = 0, fps = 0, launches = 0, peak = 0, record = 0, step = 600;
    long long record_at = 0;
    double bands[6] = {};
    Counts systems, versions, countries, resolutions;
    std::vector<double> history;
    std::vector<Session> sessions;
};

struct Reply {
    bool ok = false;
    std::wstring error;
    Census census;
};

const wchar_t* country_name(const std::wstring& code) {
    static const struct { const wchar_t *code, *name; } names[] = {
        {L"FR", L"France"}, {L"US", L"United States"}, {L"CA", L"Canada"}, {L"GB", L"United Kingdom"},
        {L"DE", L"Germany"}, {L"ES", L"Spain"}, {L"IT", L"Italy"}, {L"PT", L"Portugal"}, {L"BR", L"Brazil"},
        {L"MX", L"Mexico"}, {L"AR", L"Argentina"}, {L"CL", L"Chile"}, {L"CO", L"Colombia"}, {L"PE", L"Peru"},
        {L"BE", L"Belgium"}, {L"CH", L"Switzerland"}, {L"NL", L"Netherlands"}, {L"LU", L"Luxembourg"},
        {L"AT", L"Austria"}, {L"PL", L"Poland"}, {L"CZ", L"Czechia"}, {L"SE", L"Sweden"}, {L"NO", L"Norway"},
        {L"DK", L"Denmark"}, {L"FI", L"Finland"}, {L"IE", L"Ireland"}, {L"RU", L"Russia"}, {L"UA", L"Ukraine"},
        {L"TR", L"Turkey"}, {L"GR", L"Greece"}, {L"RO", L"Romania"}, {L"HU", L"Hungary"}, {L"JP", L"Japan"},
        {L"KR", L"South Korea"}, {L"CN", L"China"}, {L"TW", L"Taiwan"}, {L"HK", L"Hong Kong"}, {L"SG", L"Singapore"},
        {L"MY", L"Malaysia"}, {L"ID", L"Indonesia"}, {L"PH", L"Philippines"}, {L"TH", L"Thailand"},
        {L"VN", L"Vietnam"}, {L"IN", L"India"}, {L"AU", L"Australia"}, {L"NZ", L"New Zealand"},
        {L"ZA", L"South Africa"}, {L"MA", L"Morocco"}, {L"DZ", L"Algeria"}, {L"TN", L"Tunisia"}, {L"EG", L"Egypt"},
        {L"SA", L"Saudi Arabia"}, {L"AE", L"Emirates"}, {L"IL", L"Israel"}, {L"SN", L"Senegal"},
        {L"CI", L"Ivory Coast"}, {L"RE", L"Reunion"}, {L"XX", L"Unknown"},
    };
    for (const auto& n : names)
        if (code == n.code) return n.name;
    return nullptr;
}

std::wstring system_name(const std::string& id) {
    if (id == "windows") return L"Windows";
    if (id == "linux") return L"Linux";
    if (id == "steamdeck") return L"Steam Deck";
    return widen(id);
}

Counts counts(const Json* value, int kind) {   // 0 plain, 1 system, 2 version, 3 country
    Counts out;
    if (value)
        for (size_t i = 0; i < value->keys.size(); i++) {
            const std::string& name = value->keys[i];
            const Json& count = value->values[i];
            std::wstring label = kind == 1 ? system_name(name) : kind == 2 ? L"v" + widen(name) : widen(name);
            if (kind == 3)
                if (const wchar_t* full = country_name(label)) label = full;
            out.emplace_back(label, static_cast<int>(number(&count)));
        }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

Reply fetch(const std::wstring& key) {
    Reply reply;
    std::string body;
    DWORD status = 0;
    if (const wchar_t* sample = _wgetenv(L"ACR_MONITOR_SAMPLE")) {   // a saved answer, to look at the window offline
        std::ifstream file{std::filesystem::path(sample), std::ios::binary};
        body.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        status = body.empty() ? 0 : 200;
    } else {
        HINTERNET session = WinHttpOpen(L"AgeOfCalamityMonitor/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session) {
            reply.error = L"Could not start the connection";
            return reply;
        }
        WinHttpSetTimeouts(session, 5000, 5000, 8000, 8000);
        HINTERNET connection = WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", kPath, nullptr, WINHTTP_NO_REFERER,
                                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                       : nullptr;
        if (request) {
            std::wstring headers = L"X-Key: " + key + L"\r\n";
            if (WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr)) {
                DWORD length = sizeof status;
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX);
                char buffer[8192];
                DWORD read = 0;
                while (WinHttpReadData(request, buffer, sizeof buffer, &read) && read > 0 && body.size() < (8u << 20))
                    body.append(buffer, read);
            }
            WinHttpCloseHandle(request);
        }
        if (connection) WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
    }
    if (status == 0) return reply.error = L"Server unreachable", reply;
    if (status == 404) return reply.error = L"Key refused", reply;
    if (status != 200) return reply.error = L"Server error " + std::to_wstring(status), reply;
    Json data;
    Parser parser{body};
    if (!parser.parse(data) || data.kind != Json::Kind::Object) return reply.error = L"Unreadable answer", reply;
    Census& c = reply.census;
    c.players = static_cast<int>(number(data.get("players")));
    c.fps = static_cast<int>(number(data.get("fps")));
    c.step = std::max(60, static_cast<int>(number(data.get("step"))));
    if (const Json* t = data.get("today")) {
        c.launches = static_cast<int>(number(t->get("launches")));
        c.peak = static_cast<int>(number(t->get("peak")));
    }
    if (const Json* r = data.get("record")) {
        c.record = static_cast<int>(number(r->get("peak")));
        c.record_at = static_cast<long long>(number(r->get("at")));
    }
    if (const Json* b = data.get("bands")) {
        static const char* names[6] = {"<30", "30-44", "45-59", "60-89", "90-119", "120+"};
        for (int i = 0; i < 6; i++) c.bands[i] = number(b->get(names[i]));
    }
    c.systems = counts(data.get("systems"), 1);
    c.versions = counts(data.get("versions"), 2);
    c.countries = counts(data.get("countries"), 3);
    c.resolutions = counts(data.get("resolutions"), 0);
    if (const Json* h = data.get("history"))
        for (const Json& v : h->list) c.history.push_back(number(&v));
    if (const Json* list = data.get("sessions"))
        for (const Json& s : list->list) {
            Session out;
            auto txt = [&](const char* k) { const Json* v = s.get(k); return v ? v->text : std::string(); };
            std::wstring code = widen(txt("country"));
            const wchar_t* full = country_name(code);
            out.country = full ? full : code;
            out.system = system_name(txt("system"));
            out.version = L"v" + widen(txt("version"));
            out.resolution = widen(txt("resolution"));
            out.fps = static_cast<int>(number(s.get("fps")));
            out.scale = static_cast<int>(number(s.get("scale")));
            out.minutes = static_cast<int>(number(s.get("minutes")));
            c.sessions.push_back(out);
        }
    reply.ok = true;
    return reply;
}

// ---- state
HWND g_window;
std::wstring g_key;
bool g_busy = false, g_loaded = false, g_failing = false;
std::wstring g_error, g_updated;
Census g_census, g_before;   // the tween goes from g_before to g_census
double g_tween_start = -1e9;
int g_range = 0;             // 0: 24 hours, 1: 7 days
int g_hover_x = -1, g_hover_y = -1;
int g_scroll = 0;
RectF g_tabs[2], g_refresh_area, g_chart_area, g_table_area;
std::unique_ptr<Bitmap> g_frame;   // the last full drawing, the live dot is drawn over it
bool g_dirty = true;
PointF g_dot;

double now_ms() { return static_cast<double>(GetTickCount64()); }
double ease(double t) { t = std::clamp(t, 0.0, 1.0); return 1 - std::pow(1 - t, 3); }
double tween() { return ease((now_ms() - g_tween_start) / kTweenMs); }
double mix(double a, double b) { return a + (b - a) * tween(); }
bool tweening() { return now_ms() - g_tween_start < kTweenMs; }

std::wstring read_key() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::ifstream file(std::filesystem::path(path).parent_path() / "monitor_key.txt");
    std::string key;
    std::getline(file, key);
    while (!key.empty() && std::isspace(static_cast<unsigned char>(key.back()))) key.pop_back();
    return widen(key);
}

void refresh() {
    if (g_busy || g_key.empty()) return;
    g_busy = true;
    g_dirty = true;
    InvalidateRect(g_window, nullptr, FALSE);
    std::wstring key = g_key;
    HWND window = g_window;
    std::thread([key, window] {
        auto* reply = new Reply(fetch(key));
        if (!PostMessageW(window, kReport, 0, reinterpret_cast<LPARAM>(reply))) delete reply;
    }).detach();
}

// ---- drawing helpers
struct Fonts {
    FontFamily ui{L"Segoe UI"}, semi{L"Segoe UI Semibold"}, display{L"Bahnschrift"};
    Font title{&display, 22, FontStyleBold, UnitPixel};
    Font huge{&display, 46, FontStyleBold, UnitPixel};
    Font big{&display, 26, FontStyleBold, UnitPixel};
    Font label{&semi, 14, FontStyleRegular, UnitPixel};
    Font body{&ui, 14, FontStyleRegular, UnitPixel};
    Font small{&ui, 12, FontStyleRegular, UnitPixel};
    Font caps{&semi, 11, FontStyleRegular, UnitPixel};
    Font mono{&display, 15, FontStyleRegular, UnitPixel};
};

void rounded(GraphicsPath& path, RectF r, REAL radius) {
    REAL d = std::min(radius * 2, std::min(r.Width, r.Height));
    if (d <= 0) return path.AddRectangle(r), void();
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

void fill_round(Graphics& g, RectF r, REAL radius, const Brush& brush) {
    GraphicsPath path;
    rounded(path, r, radius);
    g.FillPath(&brush, &path);
}

void card(Graphics& g, RectF r, const Color& accent) {
    for (int i = 3; i >= 1; i--) {   // soft glow of the accent around the card
        GraphicsPath glow;
        rounded(glow, RectF(r.X - i * 2.0f, r.Y - i * 2.0f, r.Width + i * 4.0f, r.Height + i * 4.0f), 16 + i * 2.0f);
        Pen pen(alpha(accent, static_cast<BYTE>(10 + 6 * (3 - i))), 2);
        g.DrawPath(&pen, &glow);
    }
    GraphicsPath path;
    rounded(path, r, 14);
    LinearGradientBrush fill(PointF(r.X, r.Y), PointF(r.X, r.GetBottom()), kCardTop, kCard);
    g.FillPath(&fill, &path);
    LinearGradientBrush edge(PointF(r.X, r.Y), PointF(r.X, r.GetBottom()), kEdgeHi, kEdge);
    Pen pen(&edge, 1);
    g.DrawPath(&pen, &path);
    LinearGradientBrush shine(PointF(r.X, r.Y), PointF(r.GetRight(), r.Y), alpha(accent, 0), alpha(accent, 200));
    g.FillRectangle(&shine, r.X + 16, r.Y, r.Width - 32, 2.0f);
}

REAL width_of(Graphics& g, const std::wstring& s, const Font& f) {
    RectF box;
    g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), StringFormat::GenericTypographic(), &box);
    return box.Width;
}

void text(Graphics& g, const std::wstring& s, const Font& f, const Color& c, REAL x, REAL y) {
    SolidBrush brush(c);
    g.DrawString(s.c_str(), -1, &f, PointF(x, y), StringFormat::GenericTypographic(), &brush);
}

void text_right(Graphics& g, const std::wstring& s, const Font& f, const Color& c, REAL right, REAL y) {
    text(g, s, f, c, right - width_of(g, s, f), y);
}

void text_center(Graphics& g, const std::wstring& s, const Font& f, const Color& c, RectF area) {
    StringFormat format;
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    SolidBrush brush(c);
    g.DrawString(s.c_str(), -1, &f, area, &format, &brush);
}

void caps(Graphics& g, const Fonts& f, const std::wstring& s, REAL x, REAL y, const Color& c = kMuted) {
    REAL cx = x;   // letter-spaced small capitals
    for (wchar_t ch : s) {
        std::wstring one(1, ch);
        if (ch != L' ') text(g, one, f.caps, c, cx, y);
        cx += (ch == L' ' ? 4.0f : width_of(g, one, f.caps)) + 1.6f;
    }
}

Color fps_color(double fps) {
    return fps <= 0 ? kFaint : fps < 30 ? kRed : fps < 45 ? kOrange : fps < 60 ? kAmber : fps < 90 ? kGreen : kCyan;
}

std::wstring played(int minutes) {
    wchar_t s[32];
    if (minutes < 1) return L"just started";
    if (minutes < 60) std::swprintf(s, 32, L"%d min", minutes);
    else std::swprintf(s, 32, L"%d h %02d", minutes / 60, minutes % 60);
    return s;
}

std::wstring clock_text(time_t t, bool day) {
    tm local{};
    localtime_s(&local, &t);
    wchar_t s[32];
    static const wchar_t* days[] = {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
    if (day) std::swprintf(s, 32, L"%s %02d:%02d", days[local.tm_wday], local.tm_hour, local.tm_min);
    else std::swprintf(s, 32, L"%02d:%02d", local.tm_hour, local.tm_min);
    return s;
}

// ---- pieces of the window
void stat(Graphics& g, const Fonts& f, RectF r, const Color& accent, const std::wstring& title, double value,
          const std::wstring& suffix, const std::wstring& hint, const Color& value_color) {
    card(g, r, accent);
    caps(g, f, title, r.X + 20, r.Y + 18);
    std::wstring v = g_loaded ? std::to_wstring(static_cast<long long>(std::llround(value))) : L"–";
    text(g, v, f.huge, value_color, r.X + 18, r.Y + 36);
    if (!suffix.empty()) text(g, suffix, f.label, kMuted, r.X + 24 + width_of(g, v, f.huge), r.Y + 66);
    text(g, hint, f.small, kFaint, r.X + 20, r.GetBottom() - 26);
}

std::vector<double> series(const Census& c) {   // the chart's points: 24 h of 10 minutes, or 7 days of hours
    std::vector<double> out;
    const auto& h = c.history;
    if (h.empty()) return out;
    if (g_range == 0) {
        size_t n = std::min<size_t>(h.size(), 86400 / c.step);
        out.assign(h.end() - static_cast<long>(n), h.end());
    } else {
        size_t per = std::max<size_t>(1, 3600 / c.step);
        for (size_t i = h.size() % per; i + per <= h.size(); i += per)
            out.push_back(*std::max_element(h.begin() + static_cast<long>(i), h.begin() + static_cast<long>(i + per)));
    }
    return out;
}

void chart(Graphics& g, const Fonts& f, RectF r) {
    card(g, r, kCyan);
    caps(g, f, L"PLAYERS OVER TIME", r.X + 20, r.Y + 18);
    // the two range tabs
    const wchar_t* names[2] = {L"24 hours", L"7 days"};
    REAL tx = r.GetRight() - 20;
    for (int i = 1; i >= 0; i--) {
        REAL w = width_of(g, names[i], f.label) + 26;
        tx -= w;
        g_tabs[i] = RectF(tx, r.Y + 12, w, 26);
        tx -= 6;
        bool on = g_range == i;
        SolidBrush back(on ? alpha(kCyan, 46) : alpha(kEdge, 120));
        fill_round(g, g_tabs[i], 13, back);
        text_center(g, names[i], f.label, on ? kCyan : kMuted, g_tabs[i]);
    }
    RectF plot(r.X + 54, r.Y + 58, r.Width - 76, r.Height - 96);
    g_chart_area = plot;
    std::vector<double> now = series(g_census), before = series(g_before);
    double top = 1;
    for (double v : now) top = std::max(top, v);
    double tick = std::max(1.0, std::ceil(top * 1.15 / 4));   // four even steps
    top = tick * 4;
    // grid
    Pen grid(alpha(kEdge, 150), 1);
    grid.SetDashStyle(DashStyleDot);
    for (int i = 0; i <= 4; i++) {
        REAL y = plot.GetBottom() - plot.Height * i / 4;
        g.DrawLine(&grid, plot.X, y, plot.GetRight(), y);
        text_right(g, std::to_wstring(static_cast<int>(std::lround(top * i / 4))), f.small, kFaint, plot.X - 10, y - 8);
    }
    if (now.size() < 2) {
        text_center(g, g_loaded ? L"No history yet" : L"", f.body, kMuted, plot);
        return;
    }
    size_t n = now.size();
    REAL dx = plot.Width / static_cast<REAL>(n - 1);
    std::vector<PointF> points(n);
    double reveal = tween();
    for (size_t i = 0; i < n; i++) {
        double was = i < before.size() && before.size() == n ? before[i] : 0;
        double v = was + (now[i] - was) * reveal;
        points[i] = PointF(plot.X + dx * static_cast<REAL>(i), plot.GetBottom() - static_cast<REAL>(v / top) * plot.Height);
    }
    // x labels
    time_t end = std::time(nullptr);
    long span = g_range == 0 ? g_census.step : 3600;
    int every = g_range == 0 ? 24 : 24;   // every 4 hours, or every day
    for (size_t i = n - 1;; i -= std::min<size_t>(i, static_cast<size_t>(every))) {
        time_t t = end - static_cast<time_t>(n - 1 - i) * span;
        std::wstring s = g_range == 0 ? clock_text(t, false) : clock_text(t, true).substr(0, 3);
        REAL w = width_of(g, s, f.small);
        text(g, s, f.small, kFaint, std::clamp(points[i].X - w / 2, plot.X - 10, plot.GetRight() - w), plot.GetBottom() + 10);
        if (i == 0) break;
    }
    // area under the curve, then the curve with its glow
    GraphicsPath area;
    area.AddCurve(points.data(), static_cast<INT>(n), 0.35f);
    area.AddLine(points.back(), PointF(points.back().X, plot.GetBottom()));
    area.AddLine(PointF(points.back().X, plot.GetBottom()), PointF(points.front().X, plot.GetBottom()));
    area.CloseFigure();
    LinearGradientBrush under(PointF(0, plot.Y), PointF(0, plot.GetBottom() + 1), alpha(kCyan, 110), alpha(kCyan, 0));
    g.FillPath(&under, &area);
    for (int w = 8; w >= 2; w -= 3) {
        Pen glow(alpha(kCyan, static_cast<BYTE>(w == 2 ? 255 : 26)), static_cast<REAL>(w));
        glow.SetLineJoin(LineJoinRound);
        g.DrawCurve(&glow, points.data(), static_cast<INT>(n), 0.35f);
    }
    // the point under the mouse
    if (g_hover_x >= plot.X && g_hover_x <= plot.GetRight() && g_hover_y >= plot.Y - 20 && g_hover_y <= plot.GetBottom() + 20) {
        size_t i = std::min(n - 1, static_cast<size_t>(std::lround((g_hover_x - plot.X) / dx)));
        PointF p = points[i];
        Pen line(alpha(kText, 70), 1);
        g.DrawLine(&line, p.X, plot.Y, p.X, plot.GetBottom());
        SolidBrush ring(alpha(kCyan, 60)), dot(kText);
        g.FillEllipse(&ring, p.X - 9, p.Y - 9, 18.0f, 18.0f);
        g.FillEllipse(&dot, p.X - 4, p.Y - 4, 8.0f, 8.0f);
        time_t t = end - static_cast<time_t>(n - 1 - i) * span;
        int v = static_cast<int>(std::lround(now[i]));
        std::wstring when = clock_text(t, g_range == 1), what = std::to_wstring(v) + (v == 1 ? L" player" : L" players");
        REAL w = std::max(width_of(g, when, f.small), width_of(g, what, f.label)) + 24;
        RectF tip(std::clamp(p.X - w / 2, plot.X, plot.GetRight() - w), std::max(plot.Y, p.Y - 62), w, 46);
        SolidBrush back(Color(240, 12, 18, 32));
        fill_round(g, tip, 8, back);
        GraphicsPath edge;
        rounded(edge, tip, 8);
        Pen border(alpha(kCyan, 140), 1);
        g.DrawPath(&border, &edge);
        text(g, when, f.small, kMuted, tip.X + 12, tip.Y + 6);
        text(g, what, f.label, kText, tip.X + 12, tip.Y + 22);
    }
}

void bars(Graphics& g, const Fonts& f, RectF r, const std::wstring& title, const Color& accent, const Counts& items,
          size_t max_rows) {
    card(g, r, accent);
    caps(g, f, title, r.X + 20, r.Y + 18);
    REAL y = r.Y + 48;
    if (items.empty()) {
        text_center(g, g_loaded ? L"Nobody yet" : L"", f.body, kFaint, RectF(r.X, r.Y + 30, r.Width, r.Height - 30));
        return;
    }
    int total = 0;
    for (const auto& it : items) total += it.second;
    const REAL row = std::min<REAL>(34, (r.GetBottom() - 16 - y) / static_cast<REAL>(std::min(items.size(), max_rows)));
    for (size_t i = 0; i < items.size() && i < max_rows && y + row <= r.GetBottom() - 8; i++) {
        const auto& [name, count] = items[i];
        const Color& c = kSeries[i % (sizeof kSeries / sizeof kSeries[0])];
        text(g, name, f.body, kText, r.X + 20, y);
        std::wstring v = std::to_wstring(count);
        text_right(g, v, f.label, c, r.GetRight() - 20, y);
        REAL full = r.Width - 40, share = total ? static_cast<REAL>(count) / total : 0;
        RectF track(r.X + 20, y + 19, full, 5);
        SolidBrush back(alpha(kEdge, 160));
        fill_round(g, track, 2.5f, back);
        REAL w = full * share * static_cast<REAL>(tween());
        if (w > 1) {
            LinearGradientBrush bar(PointF(track.X, 0), PointF(track.X + w + 1, 0), alpha(c, 120), c);
            fill_round(g, RectF(track.X, track.Y, w, track.Height), 2.5f, bar);
        }
        y += row;
    }
}

void fps_panel(Graphics& g, const Fonts& f, RectF r) {
    card(g, r, kGreen);
    caps(g, f, L"FRAME RATE OF EVERY GAME", r.X + 20, r.Y + 18);
    static const wchar_t* names[6] = {L"<30", L"30-44", L"45-59", L"60-89", L"90-119", L"120+"};
    static const Color colors[6] = {kRed, kOrange, kAmber, kGreen, kCyan, kViolet};
    double top = 1;
    for (double b : g_census.bands) top = std::max(top, b);
    RectF plot(r.X + 20, r.Y + 52, r.Width - 40, r.Height - 92);
    REAL slot = plot.Width / 6, w = std::min<REAL>(slot - 14, 46);
    for (int i = 0; i < 6; i++) {
        double v = mix(g_before.bands[i], g_census.bands[i]);
        REAL h = static_cast<REAL>(v / top) * (plot.Height - 18);
        REAL x = plot.X + slot * i + (slot - w) / 2;
        SolidBrush track(alpha(kEdge, 110));
        fill_round(g, RectF(x, plot.Y + 18, w, plot.Height - 18), 6, track);
        if (h > 1) {
            LinearGradientBrush bar(PointF(0, plot.GetBottom() - h), PointF(0, plot.GetBottom() + 1), colors[i], alpha(colors[i], 90));
            fill_round(g, RectF(x, plot.GetBottom() - h, w, h), 6, bar);
        }
        std::wstring count = std::to_wstring(static_cast<int>(std::lround(g_census.bands[i])));
        text_center(g, count, f.label, g_census.bands[i] > 0 ? colors[i] : kFaint, RectF(x - 10, plot.GetBottom() - h - 22, w + 20, 18));
        text_center(g, names[i], f.small, kMuted, RectF(x - 12, plot.GetBottom() + 8, w + 24, 18));
    }
}

void sessions(Graphics& g, const Fonts& f, RectF r) {
    card(g, r, kGold);
    caps(g, f, L"GAMES RUNNING NOW", r.X + 20, r.Y + 18);
    g_table_area = r;
    REAL cols[6] = {r.X + 20, r.X + r.Width * 0.24f, r.X + r.Width * 0.40f, r.X + r.Width * 0.52f,
                    r.X + r.Width * 0.64f, r.X + r.Width * 0.84f};
    const wchar_t* heads[6] = {L"COUNTRY", L"SYSTEM", L"VERSION", L"FPS", L"RESOLUTION", L"PLAYING FOR"};
    for (int i = 0; i < 6; i++) caps(g, f, heads[i], cols[i], r.Y + 46, kFaint);
    Pen line(alpha(kEdge, 200), 1);
    g.DrawLine(&line, r.X + 14, r.Y + 66, r.GetRight() - 14, r.Y + 66);
    const auto& list = g_census.sessions;
    if (list.empty()) {
        text_center(g, g_loaded ? L"Nobody is playing right now" : L"", f.body, kFaint, RectF(r.X, r.Y + 66, r.Width, r.Height - 66));
        return;
    }
    const REAL row = 36;
    int fit = std::max(1, static_cast<int>((r.GetBottom() - r.Y - 76) / row));
    g_scroll = std::clamp(g_scroll, 0, std::max(0, static_cast<int>(list.size()) - fit));
    Region clip(RectF(r.X, r.Y + 67, r.Width, r.Height - 72));
    g.SetClip(&clip);
    REAL y = r.Y + 72;
    for (size_t i = static_cast<size_t>(g_scroll); i < list.size() && y + row <= r.GetBottom(); i++, y += row) {
        const Session& s = list[i];
        if (g_hover_y >= y && g_hover_y < y + row && g_hover_x >= r.X && g_hover_x <= r.GetRight()) {
            SolidBrush hi(alpha(kGold, 18));
            fill_round(g, RectF(r.X + 10, y, r.Width - 20, row - 2), 8, hi);
        }
        text(g, s.country, f.body, kText, cols[0], y + 9);
        text(g, s.system, f.body, kText, cols[1], y + 9);
        text(g, s.version, f.body, kMuted, cols[2], y + 9);
        std::wstring fps = s.fps > 0 ? std::to_wstring(s.fps) : L"–";
        RectF pill(cols[3] - 4, y + 7, width_of(g, fps, f.label) + 20, 22);
        SolidBrush pb(alpha(fps_color(s.fps), 40));
        fill_round(g, pill, 11, pb);
        text_center(g, fps, f.label, fps_color(s.fps), pill);
        std::wstring res = s.resolution + L"  ·  " + std::to_wstring(s.scale) + L" %";
        text(g, res, f.body, kText, cols[4], y + 9);
        text(g, played(s.minutes), f.body, kGold, cols[5], y + 9);
    }
    g.ResetClip();
    if (static_cast<int>(list.size()) > fit) {
        std::wstring more = std::to_wstring(g_scroll + 1) + L"–" +
                            std::to_wstring(std::min<int>(g_scroll + fit, static_cast<int>(list.size()))) + L" of " +
                            std::to_wstring(list.size()) + L", scroll for more";
        text_right(g, more, f.small, kFaint, r.GetRight() - 20, r.Y + 18);
    }
}

void paint_frame(int pw, int ph, REAL scale) {
    g_frame = std::make_unique<Bitmap>(pw, ph, PixelFormat32bppPARGB);
    Graphics g(g_frame.get());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    LinearGradientBrush sky(PointF(0, 0), PointF(0, static_cast<REAL>(ph)), kSkyTop, kSkyBottom);
    g.FillRectangle(&sky, 0, 0, pw, ph);
    g.ScaleTransform(scale, scale);
    const REAL W = pw / scale, H = ph / scale, m = 26, gap = 18;
    Fonts f;
    // faint Sheikah rings in the corner
    for (int i = 0; i < 4; i++) {
        Pen ring(alpha(kCyan, static_cast<BYTE>(14 - i * 3)), 1.5f);
        REAL d = 260.0f + i * 120.0f;
        g.DrawEllipse(&ring, W - d * 0.55f, -d * 0.45f, d, d);
    }
    // title
    text(g, L"AGE OF CALAMITY", f.title, kGold, m, 22);
    REAL tw = width_of(g, L"AGE OF CALAMITY", f.title);
    text(g, L"RECOMP  ·  live players", f.label, kMuted, m + tw + 14, 29);
    // status pill
    std::wstring status;
    Color dot = kGreen;
    if (g_key.empty()) status = L"No key", dot = kRed;
    else if (g_busy && !g_loaded) status = L"Connecting…", dot = kAmber;
    else if (g_failing) status = g_error, dot = kRed;
    else status = g_busy ? L"Refreshing…" : L"Live  ·  " + g_updated;
    REAL sw = width_of(g, status, f.body);
    g_refresh_area = RectF(W - m - sw - 44, 18, sw + 44, 32);
    SolidBrush pill(alpha(kEdge, 150));
    fill_round(g, g_refresh_area, 16, pill);
    g_dot = PointF(g_refresh_area.X + 18, g_refresh_area.Y + 16);
    text(g, status, f.body, kText, g_refresh_area.X + 32, 26);
    SolidBrush core(dot);
    g.FillEllipse(&core, g_dot.X - 4, g_dot.Y - 4, 8.0f, 8.0f);
    if (g_key.empty()) {
        text_center(g, L"Put the census key in monitor_key.txt next to this program, then open it again.", f.body,
                    kMuted, RectF(m, 80, W - 2 * m, H - 160));
        return;
    }
    const Census& c = g_census;
    REAL y = 72, cw = (W - 2 * m - 3 * gap) / 4, ch = 132;
    stat(g, f, RectF(m, y, cw, ch), kCyan, L"PLAYING NOW", mix(g_before.players, c.players),
         c.players == 1 ? L"player" : L"players", L"Games open in the last 5 minutes", kCyan);
    std::wstring record = c.record ? L"Record " + std::to_wstring(c.record) : L"No record yet";
    if (c.record_at) record += L" on " + [](time_t t) { tm l{}; localtime_s(&l, &t); wchar_t s[16]; std::swprintf(s, 16, L"%02d/%02d", l.tm_mday, l.tm_mon + 1); return std::wstring(s); }(static_cast<time_t>(c.record_at));
    stat(g, f, RectF(m + (cw + gap), y, cw, ch), kGold, L"PEAK TODAY", mix(g_before.peak, c.peak), L"", record, kGold);
    stat(g, f, RectF(m + 2 * (cw + gap), y, cw, ch), kViolet, L"GAMES STARTED TODAY", mix(g_before.launches, c.launches),
         L"", L"Each start of the game counts once", kViolet);
    stat(g, f, RectF(m + 3 * (cw + gap), y, cw, ch), fps_color(c.fps), L"AVERAGE FPS", mix(g_before.fps, c.fps), L"fps",
         L"Over every game running now", fps_color(c.fps));
    y += ch + gap;
    REAL left = W - 2 * m;
    REAL rest = H - y - 34;
    REAL chart_h = std::max<REAL>(210, rest * 0.34f), mid_h = std::max<REAL>(196, rest * 0.27f);
    chart(g, f, RectF(m, y, left, chart_h));
    y += chart_h + gap;
    REAL w4 = (left - 3 * gap) / 4;
    fps_panel(g, f, RectF(m, y, w4 * 1.4f, mid_h));
    REAL x = m + w4 * 1.4f + gap, wr = (left - w4 * 1.4f - 3 * gap) / 3;
    bars(g, f, RectF(x, y, wr, mid_h), L"SYSTEMS", kCyan, c.systems, 4);
    bars(g, f, RectF(x + wr + gap, y, wr, mid_h), L"COUNTRIES", kGold, c.countries, 5);
    Counts mixed = c.versions;
    bars(g, f, RectF(x + 2 * (wr + gap), y, wr, mid_h), L"VERSIONS", kViolet, mixed, 5);
    y += mid_h + gap;
    sessions(g, f, RectF(m, y, left, std::max<REAL>(150, H - y - 40)));
    text(g, L"Refreshes every 15 s  ·  F5 or a click on the status refreshes now  ·  a game counts for 5 minutes after its last hello",
         f.small, kFaint, m, H - 26);
}

void paint(HDC target, int pw, int ph, REAL scale, bool full) {
    if (g_dirty || !g_frame || static_cast<int>(g_frame->GetWidth()) != pw || static_cast<int>(g_frame->GetHeight()) != ph) {
        paint_frame(pw, ph, scale);
        g_dirty = tweening();
        full = true;
    }
    Graphics screen(target);
    if (full) screen.DrawImage(g_frame.get(), 0, 0, pw, ph);
    if (g_key.empty() || g_failing) return;
    // the live dot breathes: only its square is drawn again, over a copy of the frame
    int size = static_cast<int>(32 * scale), x = static_cast<int>(g_dot.X * scale) - size / 2,
        y = static_cast<int>(g_dot.Y * scale) - size / 2;
    Bitmap patch(size, size, PixelFormat32bppPARGB);
    Graphics g(&patch);
    g.DrawImage(g_frame.get(), Rect(0, 0, size, size), x, y, size, size, UnitPixel);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    double t = std::fmod(now_ms() / 1600.0, 1.0);
    REAL r = static_cast<REAL>(4 + 10 * t) * scale, c = size / 2.0f;
    SolidBrush ring(alpha(g_busy ? kAmber : kGreen, static_cast<BYTE>(150 * (1 - t))));
    g.FillEllipse(&ring, c - r, c - r, r * 2, r * 2);
    SolidBrush core(g_busy ? kAmber : kGreen);
    g.FillEllipse(&core, c - 4 * scale, c - 4 * scale, 8 * scale, 8 * scale);
    screen.DrawImage(&patch, x, y);
}

RECT dot_rect(HWND window) {
    REAL s = static_cast<REAL>(GetDpiForWindow(window)) / 96.0f;
    int size = static_cast<int>(32 * s), x = static_cast<int>(g_dot.X * s) - size / 2, y = static_cast<int>(g_dot.Y * s) - size / 2;
    return RECT{x, y, x + size, y + size};
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE: {
        g_window = window;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, 20, &dark, sizeof dark);
        COLORREF caption = RGB(9, 13, 26);
        DwmSetWindowAttribute(window, 35, &caption, sizeof caption);
        g_key = read_key();
        if (g_key.empty() && _wgetenv(L"ACR_MONITOR_SAMPLE")) g_key = L"sample";
        SetTimer(window, kFetchTimer, kRefreshMs, nullptr);
        SetTimer(window, kFrameTimer, 33, nullptr);
        refresh();
        return 0;
    }
    case WM_TIMER:
        if (wparam == kFetchTimer) refresh();
        else if (g_dirty || tweening()) g_dirty = true, InvalidateRect(window, nullptr, FALSE);
        else {
            RECT r = dot_rect(window);
            InvalidateRect(window, &r, FALSE);
        }
        return 0;
    case kReport: {
        std::unique_ptr<Reply> reply(reinterpret_cast<Reply*>(lparam));
        g_busy = false;
        if (reply->ok) {
            g_before = g_loaded ? g_census : Census{};
            g_census = std::move(reply->census);
            g_loaded = true;
            g_failing = false;
            g_tween_start = now_ms();
            g_updated = clock_text(std::time(nullptr), false);
        } else {
            g_failing = true;
            g_error = reply->error;
        }
        g_dirty = true;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        REAL s = static_cast<REAL>(GetDpiForWindow(window)) / 96.0f;
        g_hover_x = static_cast<int>(GET_X_LPARAM(lparam) / s);
        g_hover_y = static_cast<int>(GET_Y_LPARAM(lparam) / s);
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        g_dirty = true;
        return 0;
    }
    case WM_MOUSELEAVE:
        g_hover_x = g_hover_y = -1;
        g_dirty = true;
        return 0;
    case WM_MOUSEWHEEL:
        if (g_table_area.Contains(static_cast<REAL>(g_hover_x), static_cast<REAL>(g_hover_y))) {
            g_scroll += GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -2 : 2;
            g_dirty = true;
        }
        return 0;
    case WM_LBUTTONUP: {
        REAL s = static_cast<REAL>(GetDpiForWindow(window)) / 96.0f;
        REAL x = GET_X_LPARAM(lparam) / s, y = GET_Y_LPARAM(lparam) / s;
        if (g_refresh_area.Contains(x, y)) refresh();
        for (int i = 0; i < 2; i++)
            if (g_tabs[i].Contains(x, y) && g_range != i) {
                g_before = g_census;
                g_before.history.clear();
                g_range = i;
                g_tween_start = now_ms();
                g_dirty = true;
            }
        return 0;
    }
    case WM_KEYDOWN:
        if (wparam == VK_F5) refresh();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
        REAL s = static_cast<REAL>(GetDpiForWindow(window)) / 96.0f;
        info->ptMinTrackSize = {static_cast<LONG>(1060 * s), static_cast<LONG>(820 * s)};
        return 0;
    }
    case WM_SIZE:
    case WM_DPICHANGED:
        g_dirty = true;
        if (message == WM_DPICHANGED) {
            auto* r = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        RECT client;
        GetClientRect(window, &client);
        if (client.right > 0 && client.bottom > 0)
            paint(dc, client.right, client.bottom, static_cast<REAL>(GetDpiForWindow(window)) / 96.0f,
                  (ps.rcPaint.right - ps.rcPaint.left) * (ps.rcPaint.bottom - ps.rcPaint.top) > 64 * 64 * 4);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}   // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;
    ULONG_PTR token;
    GdiplusStartup(&token, &input, nullptr);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"AgeOfCalamityMonitor";
    RegisterClassExW(&wc);
    UINT dpi = GetDpiForSystem();
    int w = MulDiv(1320, static_cast<int>(dpi), 96), h = MulDiv(1000, static_cast<int>(dpi), 96);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Age of Calamity · Live players", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, w, h, nullptr, nullptr, instance, nullptr);
    ShowWindow(window, show);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    GdiplusShutdown(token);
    return 0;
}
