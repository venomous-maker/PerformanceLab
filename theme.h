#ifndef THEME_H
#define THEME_H

#include <QString>
#include <QVector>

// ---------------------------------------------------------------------------
// Design-system macros
// ---------------------------------------------------------------------------
#define PL_APP_NAME            "Performance Lab"
#define PL_APP_VERSION         "2.0"
#define PL_SIDEBAR_WIDTH       210
#define PL_GAUGE_SIZE          190
#define PL_ACCENT_GREEN        "#4CAF50"
#define PL_ACCENT_BLUE         "#3d8bfd"
#define PL_ACCENT_ORANGE       "#ff8c42"
#define PL_ACCENT_PURPLE       "#9c6ade"
#define PL_COLOR_SUCCESS       "#4CAF50"
#define PL_COLOR_WARN          "#ff8c42"
#define PL_COLOR_ERROR         "#f0524c"
#define PL_COLOR_INFO          "#3d8bfd"

// Wrap a hex string in a QColor-friendly QString (handy inside .arg() chains).
#define PL_HEX(c)              QStringLiteral(c)
// Build "rgba(r,g,b,a)" from components — used for translucent overlays.
#define PL_RGBA(r, g, b, a)    QString("rgba(%1,%2,%3,%4)").arg(r).arg(g).arg(b).arg(a)

// ---------------------------------------------------------------------------
// Custom types
// ---------------------------------------------------------------------------

// Identifies each page in the QStackedWidget. Kept in sync with the sidebar.
enum class PageId {
    Dashboard = 0,
    Processes,
    LoadTest,
    Routes,
    Network,
    Request,
    Metrics,
    Results,
    Logs,
    Settings,
    Count
};

// A single sidebar navigation entry.
struct NavItem {
    QString icon;     // emoji / glyph shown before the label
    QString label;    // human-readable name
    PageId  page;     // page this entry switches to
};

// Colour palette for one theme (dark or light). Drives the global stylesheet.
struct Palette {
    QString background;   // window background
    QString surface;      // cards / panels
    QString surfaceAlt;   // sidebar / inputs
    QString border;
    QString text;
    QString textMuted;
    QString accent;       // primary accent (user-selectable)

    // Convenience: produce the default dark palette.
    static Palette dark(const QString &accentColor) {
        return Palette{
            PL_HEX("#181a1f"), PL_HEX("#21252b"), PL_HEX("#15171c"),
            PL_HEX("#2c313a"), PL_HEX("#e6e8eb"), PL_HEX("#8a92a0"),
            accentColor
        };
    }

    // Convenience: produce the default light palette.
    static Palette light(const QString &accentColor) {
        return Palette{
            PL_HEX("#f4f6f8"), PL_HEX("#ffffff"), PL_HEX("#eef1f4"),
            PL_HEX("#d9dee4"), PL_HEX("#1d2127"), PL_HEX("#6b7280"),
            accentColor
        };
    }
};

// Describes a live-metric tile on the Metrics page so the set is data-driven.
struct MetricSpec {
    QString key;     // identifier used when updating
    QString title;   // tile caption
    QString color;   // accent colour for the value
};

// A finished test run, appended to the Results history table.
struct TestRunSummary {
    QString  timestamp;
    QString  endpoint;
    QString  method;
    int      totalRequests = 0;
    int      successRequests = 0;
    int      failedRequests = 0;
    double   avgLatency = 0.0;
    double   errorRate = 0.0;
    double   throughput = 0.0;
};

inline QVector<NavItem> defaultNavItems() {
    return {
            {"\uf015", "Dashboard", PageId::Dashboard}, // fa-home
            {"\uf2db", "Processes", PageId::Processes}, // fa-microchip
            {"\uf0e7", "Load Test", PageId::LoadTest},  // fa-bolt
            {"\uf4d7", "Routes",    PageId::Routes},    // fa-route
            {"\uf6ff", "Network",   PageId::Network},   // fa-network-wired
            {"\uf544", "Request",   PageId::Request},   // fa-paper-plane
            {"\uf080", "Metrics",   PageId::Metrics},   // fa-chart-bar
            {"\uf15c", "Results",   PageId::Results},   // fa-file-alt
            {"\uf1da", "Logs",      PageId::Logs},      // fa-history
            {"\uf013", "Settings",  PageId::Settings},  // fa-cog
        };
}

#endif // THEME_H
