/*
 * Apex OS M45 WO 8 — Genuine Upstream Windows x64/MinGW-w64 PE Qt Reference Fixture
 *
 * Built against real upstream Qt 5 Widgets (MinGW-w64 x86_64).
 * Establishes the Windows reference baseline and runs identically against Apex OS.
 *
 * Behavior:
 *   - Opens a 360x220 top-level QWidget titled "Apex WO8 Qt Reference".
 *   - Initial state (IDLE): solid blue (#1E50A0) with a QPushButton ("Toggle State [IDLE]").
 *   - On button click OR Space/Return key: transitions to ACTIVE, repaints solid green (#1E963C),
 *     updates button text to "Toggle State [ACTIVE]", and logs [WO8_QT] STATE_CHANGED=ACTIVE.
 *   - On Escape OR WM_CLOSE: logs [WO8_QT] CLEAN_CLOSE and exits with code 0.
 */

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>
#include <cstdio>
#include <cstring>

static FILE *g_log_fp = nullptr;

static void wo8_log(const char *line) {
    std::fprintf(stderr, "%s\n", line);
    std::fflush(stderr);
    if (g_log_fp) {
        std::fprintf(g_log_fp, "%s\n", line);
        std::fflush(g_log_fp);
    }
}

class Wo8QtWindow : public QWidget {
public:
    explicit Wo8QtWindow(QWidget *parent = nullptr)
        : QWidget(parent), m_active(false), m_button(nullptr) {
        setWindowTitle(QStringLiteral("Apex WO8 Qt Reference"));
        setFixedSize(360, 220);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(60, 75, 60, 75);
        m_button = new QPushButton(QStringLiteral("Toggle State [IDLE]"), this);
        m_button->setMinimumHeight(48);
        layout->addWidget(m_button);

        QObject::connect(m_button, &QPushButton::clicked, this, [this]() {
            toggleState();
        });
    }

    void toggleState() {
        m_active = !m_active;
        if (m_active) {
            m_button->setText(QStringLiteral("Toggle State [ACTIVE]"));
            wo8_log("[WO8_QT] STATE_CHANGED=ACTIVE");
        } else {
            m_button->setText(QStringLiteral("Toggle State [IDLE]"));
            wo8_log("[WO8_QT] STATE_CHANGED=IDLE");
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        QPainter painter(this);
        const QColor bg = m_active ? QColor(0x1E, 0x96, 0x3C) : QColor(0x1E, 0x50, 0xA0);
        painter.fillRect(rect(), bg);
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            toggleState();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            close();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void closeEvent(QCloseEvent *event) override {
        wo8_log("[WO8_QT] CLEAN_CLOSE");
        event->accept();
    }

private:
    bool m_active;
    QPushButton *m_button;
};

int main(int argc, char *argv[]) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--log") == 0) {
            g_log_fp = std::fopen(argv[i + 1], "w");
        }
    }

    QApplication app(argc, argv);

    char info_buf[256];
    std::snprintf(
        info_buf,
        sizeof(info_buf),
        "[WO8_QT] PLATFORM=%s QT_VERSION=%s",
        QGuiApplication::platformName().toUtf8().constData(),
        qVersion()
    );
    wo8_log(info_buf);

    Wo8QtWindow win;
    win.show();
    win.raise();
    win.activateWindow();
    wo8_log("[WO8_QT] WINDOW_SHOWN");

    const int rc = app.exec();
    char exit_buf[64];
    std::snprintf(exit_buf, sizeof(exit_buf), "[WO8_QT] EXIT rc=%d", rc);
    wo8_log(exit_buf);

    if (g_log_fp) {
        std::fclose(g_log_fp);
        g_log_fp = nullptr;
    }
    return rc;
}
