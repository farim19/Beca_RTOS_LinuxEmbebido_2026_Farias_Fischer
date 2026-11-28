#include "mainwindow.h"
#include <QVariant>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPen>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QPixmap>
#include <QImage>
#include <QImageReader>
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QHostAddress>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <cstring>
#include <cerrno>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#endif

namespace {
const qint64 kTouchQuietMs = 60;
const qint64 kTouchDebounceMs = 130;
const qint64 kFlashHoldMs = 120;
const qint64 kCpuRamMinIntervalMs = 1000;
const qint64 kTouchWatchdogCheckMs = 250;
const qint64 kTouchWatchdogFallbackMs = 1500;

const int kEncoderClkDebounceMs = 3;
const int kEncoderSwDebounceMs = 200;
const int kSerialReconnectMs = 1000;
const int kMaxTxBufferBytes = 2048;
const int kMaxRxBufferBytes = 65536;
const int kMaxLineBufferBytes = 8192;
const int kTxStaleDropMs = 500;

const int kTouchSampleCap = 5;
const int kTouchAdcMin = 81;
const int kTouchAdcMax = 4019;

const quint16 kIconTcpPort = 5555;
const int kMaxTcpClients = 4;
const int kMaxTcpNameBytes = 256;
const quint32 kMaxTcpPngBytes = 524288;
const int kMaxTcpRecvBufferBytes = 600000;

QString formatFallbackLabel(const QString &title) {
    QString t = title.trimmed();
    if (t.length() > 10) {
        t = t.left(10);
    }
    return t;
}

QString unquoteIniValue(const QString &raw) {
    QString val = raw.trimmed();
    if (val.size() >= 2 && val.startsWith('"') && val.endsWith('"')) {
        val = val.mid(1, val.size() - 2);
        val.replace("\\\"", "\"");
        val.replace("\\\\", "\\");
    }
    return val;
}

QString formatIniValue(const QString &val) {
    if (val.isEmpty()) {
        return QString();
    }
    bool needsQuotes = (val.at(0).isSpace() || val.at(val.size() - 1).isSpace() ||
                        val.contains('"') || val.contains(';') ||
                        val.contains('#') || val.contains('=') ||
                        val.contains('\\'));
    if (!needsQuotes) {
        return val;
    }
    QString escaped = val;
    escaped.replace("\\", "\\\\");
    escaped.replace("\"", "\\\"");
    return QString("\"%1\"").arg(escaped);
}

int medianOfSmallArray(int *arr, int count) {
    std::sort(arr, arr + count);
    if (count <= 0) {
        return 0;
    }
    if ((count % 2) == 1) {
        return arr[count / 2];
    }
    return (arr[(count / 2) - 1] + arr[count / 2]) / 2;
}
} // namespace

std::atomic<bool> MainWindow::s_exitRequested(false);
std::atomic<int> MainWindow::s_signalCount(0);
int MainWindow::s_sigFd[2] = {-1, -1};
int MainWindow::ttyFd = -1;

// ============================================================================
// Widgets livianos sin QSS dinámico (cero recompilación CSS por toque)
// ============================================================================

DeckButton::DeckButton(bool compactStyle, QWidget *parent)
    : QToolButton(parent),
      m_highlighted(false),
      m_compactStyle(compactStyle) {
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setFocusPolicy(Qt::NoFocus);
}

void DeckButton::setDisplayPixmap(const QPixmap &pix) {
    if (!m_pixmap.isNull() && !pix.isNull() &&
        m_pixmap.cacheKey() == pix.cacheKey() && m_label.isEmpty()) {
        return;
    }
    m_pixmap = pix;
    m_label.clear();
    update();
}

void DeckButton::setDisplayLabel(const QString &text) {
    if (m_pixmap.isNull() && m_label == text) {
        return;
    }
    m_pixmap = QPixmap();
    m_label = text;
    update();
}

void DeckButton::clearDisplay() {
    if (m_pixmap.isNull() && m_label.isEmpty()) {
        return;
    }
    m_pixmap = QPixmap();
    m_label.clear();
    update();
}

void DeckButton::setHighlighted(bool on) {
    if (m_highlighted == on) {
        return;
    }
    m_highlighted = on;
    update();
}

void DeckButton::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QPainter p(this);
    p.fillRect(rect(), m_compactStyle ? QColor("#050505") : QColor("#121212"));
    p.setRenderHint(QPainter::Antialiasing, true);

    if (m_compactStyle) {
        QRectF box(1.0, 1.0, width() - 2.0, height() - 2.0);
        p.setBrush(QColor("#1a1a1a"));
        p.setPen(m_highlighted ? QPen(QColor("#ffffff"), 2.0) : QPen(QColor("#00b4d8"), 1.5));
        p.drawRoundedRect(box, 7.0, 7.0);

        QFont f = font();
        f.setPixelSize(12);
        f.setBold(true);
        p.setFont(f);
        p.setPen(m_highlighted ? QColor("#ffffff") : QColor("#00b4d8"));

        QRect textRect = rect().adjusted(6, 0, -6, 0);
        QString elided = QFontMetrics(f).elidedText(m_label, Qt::ElideRight, textRect.width());
        p.drawText(textRect, Qt::AlignCenter, elided);
        return;
    }

    p.setBrush(QColor("#111111"));
    if (m_highlighted) {
        p.setPen(QPen(QColor("#00e5ff"), 3.0));
        p.drawRoundedRect(QRectF(1.5, 1.5, width() - 3.0, height() - 3.0), 12.0, 12.0);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#ffffff"), 1.0));
        p.drawRoundedRect(QRectF(3.5, 3.5, width() - 7.0, height() - 7.0), 10.0, 10.0);
    } else {
        p.setPen(QPen(QColor("#2a2a2a"), 2.0));
        p.drawRoundedRect(QRectF(1.0, 1.0, width() - 2.0, height() - 2.0), 12.0, 12.0);
    }

    if (!m_pixmap.isNull()) {
        p.setRenderHint(QPainter::Antialiasing, false);
        int px = (width() - m_pixmap.width()) / 2;
        int py = (height() - m_pixmap.height()) / 2;
        p.drawPixmap(px, py, m_pixmap);
    } else if (!m_label.isEmpty()) {
        QFont f = font();
        f.setPixelSize(11);
        f.setBold(true);
        p.setFont(f);
        p.setPen(m_highlighted ? QColor("#ffffff") : QColor("#cccccc"));
        p.drawText(rect().adjusted(6, 6, -6, -6), Qt::AlignCenter | Qt::TextWordWrap, m_label);
    }
}

MicStatusWidget::MicStatusWidget(QWidget *parent)
    : QWidget(parent),
      m_volume(50),
      m_muted(false) {
    setFixedSize(74, 30);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
}

void MicStatusWidget::setIcons(const QPixmap &onPix, const QPixmap &mutePix) {
    m_iconOn = onPix;
    m_iconMute = mutePix;
    update();
}

void MicStatusWidget::setMicState(int volume, bool muted) {
    if (m_volume == volume && m_muted == muted) {
        return;
    }
    m_volume = volume;
    m_muted = muted;
    update();
}

void MicStatusWidget::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QPainter p(this);
    p.fillRect(rect(), QColor("#050505"));

    const QPixmap &ico = m_muted ? m_iconMute : m_iconOn;
    if (!ico.isNull()) {
        p.drawPixmap(2, (height() - ico.height()) / 2, ico);
    }

    QFont f = font();
    f.setPixelSize(12);
    f.setBold(true);
    p.setFont(f);
    p.setPen(m_muted ? QColor("#ff4c4c") : QColor("#cccccc"));

    QString txt = m_muted ? QString("Mute") : QString("%1%").arg(m_volume);
    p.drawText(QRect(25, 0, width() - 27, height()), Qt::AlignLeft | Qt::AlignVCenter, txt);
}

// ============================================================================
// MainWindow
// ============================================================================

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), serialPort(nullptr) {
    setWindowFlags(Qt::FramelessWindowHint);
    move(0, 0);
    setFixedSize(480, 320);
    setWindowTitle("StreamDeckHardware");

    currentProfile = 1;
    QDir().mkpath(QCoreApplication::applicationDirPath() + "/icons");

    loadProfilesIni();
    rebuildIconCache();
    setupUI();
    applyStyles();

    for (int idx = 0; idx < screenButtons.size() && idx < 8; ++idx) {
        currentBtnRenderKey[idx] = "__INIT__";
        renderButtonSlot(idx, profileBtnTitles[0][idx]);
    }
    for (int idx = 0; idx < 4; ++idx) {
        currentEncRenderKey[idx] = "__INIT__";
        renderEncoderSlot(idx, profileEncKeys[0][idx]);
    }

    int pins[4][3] = {
        {45, 44, 26}, // Encoder 1: P8_11, P8_12, P8_14
        {47, 46, 27}, // Encoder 2: P8_15, P8_16, P8_17
        {66, 67, 69}, // Encoder 3: P8_07, P8_08, P8_09
        {68, 65, 22}  // Encoder 4: P8_10, P8_18, P8_19 (GPIO 22)
    };
    const std::chrono::steady_clock::time_point pastTime =
        std::chrono::steady_clock::now() - std::chrono::seconds(1);

    for (int i = 0; i < 4; ++i) {
        encoders[i].pinClk = pins[i][0];
        encoders[i].pinDt  = pins[i][1];
        encoders[i].pinSw  = pins[i][2];
        encoders[i].fdClk  = -1;
        encoders[i].fdDt   = -1;
        encoders[i].fdSw   = -1;
        encoders[i].lastClk = 1;
        encoders[i].lastSw  = 1;
        encoders[i].value.store(50);
        encoders[i].pendingDelta.store(0);
        encoders[i].pendingMute.store(false);
        encoders[i].dirty.store(false);
        encoders[i].lastClkEdgeTime = pastTime;
        encoders[i].lastSwEdgeTime = pastTime;
        encoders[i].progressBar = progEncs[i];
    }

    saveDiskTimer = new QTimer(this);
    saveDiskTimer->setSingleShot(true);
    connect(saveDiskTimer, &QTimer::timeout, this, &MainWindow::processNextDiskSave);

    initSerialPort();
    initIconTcpServer();

#ifndef Q_OS_WIN
    if (s_sigFd[1] >= 0) {
        sigNotifier = new QSocketNotifier(s_sigFd[1], QSocketNotifier::Read, this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        connect(sigNotifier, &QSocketNotifier::activated,
                this, [this](QSocketDescriptor, QSocketNotifier::Type) {
                    onUnixSignal();
                });
#else
        connect(sigNotifier, SIGNAL(activated(int)), this, SLOT(onUnixSignal()));
#endif
    }

    touchDebounce.start();
    cpuRamThrottleTimer.start();
    initTouchAndConsole();
    if (touchFd >= 0) {
        touchNotifier = new QSocketNotifier(touchFd, QSocketNotifier::Read, this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        connect(touchNotifier, &QSocketNotifier::activated,
                this, [this](QSocketDescriptor, QSocketNotifier::Type) {
                    onTouchActivated();
                });
#else
        connect(touchNotifier, SIGNAL(activated(int)), this, SLOT(onTouchActivated()));
#endif
    }
    initGpio();

    keepRunning.store(true);
    hardwareWorker = std::thread(&MainWindow::hardwareThreadLoop, this);

    mainLoopTimer = new QTimer(this);
    connect(mainLoopTimer, &QTimer::timeout, this, &MainWindow::pollHardwareEvents);
    mainLoopTimer->start(20);
#endif
}

MainWindow::~MainWindow() {
    if (mainLoopTimer) mainLoopTimer->stop();
    if (tempTimer) tempTimer->stop();
    if (saveDiskTimer) saveDiskTimer->stop();

    if (sigNotifier) {
        sigNotifier->setEnabled(false);
        delete sigNotifier;
        sigNotifier = nullptr;
    }

    if (touchNotifier) {
        touchNotifier->setEnabled(false);
        delete touchNotifier;
        touchNotifier = nullptr;
    }

    if (iconTcpServer) {
        iconTcpServer->close();
    }
    const QList<QTcpSocket*> clients = tcpClientBuffers.keys();
    for (QTcpSocket *sock : clients) {
        if (sock) {
            sock->abort();
            sock->deleteLater();
        }
    }
    tcpClientBuffers.clear();

    keepRunning.store(false);
    if (hardwareWorker.joinable()) {
        hardwareWorker.join();
    }

    if (profileDiskDirty) {
        profileDiskDirty = false;
        saveProfilesIni();
    }
    while (!pendingIconSaves.isEmpty()) {
        PendingIconSave item = pendingIconSaves.dequeue();
        saveRawFileAtomic(item.absPath, item.pngBytes);
    }

#ifndef Q_OS_WIN
    if (touchFd >= 0) {
        ::close(touchFd);
        touchFd = -1;
    }
    if (serialFd >= 0) {
        ::close(serialFd);
        serialFd = -1;
    }
#endif
    closeGpio();
    if (serialPort && serialPort->isOpen()) {
        serialPort->close();
    }
}

void MainWindow::initSignalHandlers() {
#ifndef Q_OS_WIN
    if (s_sigFd[0] >= 0 || s_sigFd[1] >= 0) {
        return;
    }
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_sigFd) == 0) {
        for (int i = 0; i < 2; ++i) {
            int flags = ::fcntl(s_sigFd[i], F_GETFL, 0);
            if (flags >= 0) {
                ::fcntl(s_sigFd[i], F_SETFL, flags | O_NONBLOCK);
            }
            int fdFlags = ::fcntl(s_sigFd[i], F_GETFD, 0);
            if (fdFlags >= 0) {
                ::fcntl(s_sigFd[i], F_SETFD, fdFlags | FD_CLOEXEC);
            }
        }
    }
#endif
}

void MainWindow::cleanupSignalHandlers() {
#ifndef Q_OS_WIN
    for (int i = 0; i < 2; ++i) {
        if (s_sigFd[i] >= 0) {
            ::close(s_sigFd[i]);
            s_sigFd[i] = -1;
        }
    }
#endif
}

void MainWindow::cleanExit(int) {
#ifdef Q_OS_WIN
    std::_Exit(0);
#else
    int count = s_signalCount.fetch_add(1) + 1;
    if (count == 1) {
        s_exitRequested.store(true);
        if (s_sigFd[0] >= 0) {
            char b = 1;
            ssize_t ignored = ::write(s_sigFd[0], &b, 1);
            (void)ignored;
        }
    } else {
        clearFramebufferAndRestoreConsole();
        std::_Exit(1);
    }
#endif
}

void MainWindow::onUnixSignal() {
#ifndef Q_OS_WIN
    if (sigNotifier) {
        sigNotifier->setEnabled(false);
    }
    if (s_sigFd[1] >= 0) {
        char tmp[32];
        while (::read(s_sigFd[1], tmp, sizeof(tmp)) > 0) {}
    }
    QCoreApplication::quit();
#endif
}

void MainWindow::clearFramebufferAndRestoreConsole() {
#ifndef Q_OS_WIN
    int fbfd = ::open("/dev/fb0", O_RDWR);
    if (fbfd >= 0) {
        struct fb_var_screeninfo vinfo;
        struct fb_fix_screeninfo finfo;
        if (::ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == 0 &&
            ::ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
            long screensize = static_cast<long>(vinfo.yres_virtual) * static_cast<long>(finfo.line_length);
            void *fbp = ::mmap(0, static_cast<size_t>(screensize), PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
            if (fbp != MAP_FAILED) {
                std::memset(fbp, 0, static_cast<size_t>(screensize));
                ::msync(fbp, static_cast<size_t>(screensize), MS_SYNC);
                ::munmap(fbp, static_cast<size_t>(screensize));
            }
            ::ioctl(fbfd, FBIOPAN_DISPLAY, &vinfo);
        }
        ::close(fbfd);
        // Espera a que fb_ili9481 vacíe el frame negro por SPI
        ::usleep(150000);
    }

    int consoleFd = ttyFd;
    if (consoleFd < 0) {
        consoleFd = ::open("/dev/tty0", O_RDWR | O_NONBLOCK);
    }
    if (consoleFd >= 0) {
        ::ioctl(consoleFd, KDSETMODE, KD_TEXT);
        ::ioctl(consoleFd, VT_ACTIVATE, 2);
        ::usleep(30000);
        ::ioctl(consoleFd, VT_ACTIVATE, 1);
        ::usleep(80000);
        ::close(consoleFd);
        ttyFd = -1;
    }

    int tty1Fd = ::open("/dev/tty1", O_WRONLY | O_NONBLOCK);
    if (tty1Fd >= 0) {
        const char *showCursor = "\033[?25h";
        ssize_t ignored = ::write(tty1Fd, showCursor, 6);
        (void)ignored;
        ::close(tty1Fd);
    }
    ::usleep(120000);
#endif
}

void MainWindow::setupUI() {
    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 12, 0, 0);
    mainLayout->setSpacing(4);

    QHBoxLayout *topLayout = new QHBoxLayout();
    topLayout->setContentsMargins(10, 0, 10, 0);

    auto createAppWidget = [](QLabel *&iconLbl, QProgressBar *&prog, const QString &text) {
        QWidget *w = new QWidget();
        QVBoxLayout *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(3);
        v->setAlignment(Qt::AlignCenter);

        iconLbl = new QLabel(text);
        iconLbl->setFixedSize(38, 38);
        iconLbl->setProperty("class", "encIcon");
        iconLbl->setAlignment(Qt::AlignCenter);

        prog = new QProgressBar();
        prog->setFixedSize(38, 6);
        prog->setTextVisible(false);
        prog->setRange(0, 100);
        prog->setValue(50);
        prog->setProperty("class", "encProg");

        v->addWidget(iconLbl);
        v->addWidget(prog);
        return w;
    };

    QVBoxLayout *leftLayout = new QVBoxLayout();
    leftLayout->setAlignment(Qt::AlignCenter);
    QWidget *app1Widget = createAppWidget(lblEncIcons[0], progEncs[0], "App 1");
    QWidget *app2Widget = createAppWidget(lblEncIcons[1], progEncs[1], "App 2");
    leftLayout->addStretch();
    leftLayout->addWidget(app1Widget);
    leftLayout->addSpacing(82);
    leftLayout->addWidget(app2Widget);
    leftLayout->addStretch();

    QVBoxLayout *centerLayout = new QVBoxLayout();
    centerLayout->setContentsMargins(5, 10, 5, 6);

    QWidget *gridContainer = new QWidget();
    QGridLayout *gridLayout = new QGridLayout(gridContainer);
    gridLayout->setContentsMargins(0, 0, 0, 0);
    gridLayout->setHorizontalSpacing(8);
    gridLayout->setVerticalSpacing(34);
    gridLayout->setAlignment(Qt::AlignCenter);

    int btnId = 1;
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 4; ++col) {
            DeckButton *btn = new DeckButton(false, gridContainer);
            btn->setFixedSize(85, 85);
            screenButtons.append(btn);
            gridLayout->addWidget(btn, row, col);
            connect(btn, &QToolButton::clicked, this, [this, btnId]() { onScreenButtonClicked(btnId); });
            btnId++;
        }
    }
    centerLayout->addWidget(gridContainer);
    centerLayout->addStretch();

    QVBoxLayout *rightLayout = new QVBoxLayout();
    rightLayout->setAlignment(Qt::AlignCenter);
    QWidget *app3Widget = createAppWidget(lblEncIcons[2], progEncs[2], "App 3");
    QWidget *app4Widget = createAppWidget(lblEncIcons[3], progEncs[3], "App 4");
    rightLayout->addStretch();
    rightLayout->addWidget(app3Widget);
    rightLayout->addSpacing(82);
    rightLayout->addWidget(app4Widget);
    rightLayout->addStretch();

    topLayout->addLayout(leftLayout);
    topLayout->addLayout(centerLayout);
    topLayout->addLayout(rightLayout);
    mainLayout->addLayout(topLayout);

    QFrame *displayBar = new QFrame();
    displayBar->setObjectName("DisplayBar");
    displayBar->setFixedHeight(45);

    QHBoxLayout *barLayout = new QHBoxLayout(displayBar);
    barLayout->setContentsMargins(6, 0, 6, 0);
    barLayout->setAlignment(Qt::AlignVCenter);
    barLayout->setSpacing(8);

    btnAudioOut = new DeckButton(true, displayBar);
    btnAudioOut->setFixedSize(112, 34);
    btnAudioOut->setDisplayLabel("Audio");
    connect(btnAudioOut, &QToolButton::clicked, this, &MainWindow::onAudioSwitchClicked);

    micStatusWidget = new MicStatusWidget(displayBar);
    micStatusWidget->setIcons(micOnPixmap20, micMutePixmap20);
    micStatusWidget->setMicState(lastMicVol, lastMicMuted);

    lblClock = new QLabel("--:--");
    lblClock->setFixedSize(48, 30);
    lblClock->setAlignment(Qt::AlignCenter);
    lblClock->setProperty("class", "barText");

    lblTemp = new QLabel("--°C");
    lblTemp->setFixedSize(46, 30);
    lblTemp->setAlignment(Qt::AlignCenter);
    lblTemp->setProperty("class", "barText");

    lblCpuRam = new QLabel("C:--% R:--%");
    lblCpuRam->setFixedSize(124, 30);
    lblCpuRam->setAlignment(Qt::AlignCenter);
    lblCpuRam->setProperty("class", "barText");

    barLayout->addWidget(btnAudioOut);
    barLayout->addWidget(micStatusWidget);
    barLayout->addStretch();
    barLayout->addWidget(lblClock);
    barLayout->addWidget(lblTemp);
    barLayout->addWidget(lblCpuRam);

    mainLayout->addWidget(displayBar);

    detectThermalSensorPath();
    if (hasThermalSensor) {
        tempTimer = new QTimer(this);
        connect(tempTimer, &QTimer::timeout, this, &MainWindow::updateBoardTemp);
        tempTimer->start(5000);
        updateBoardTemp();
    } else {
        lblTemp->setProperty("class", "profileText");
        updateProfileIndicator();
    }
}

void MainWindow::detectThermalSensorPath() {
    thermalSensorPath.clear();
    hasThermalSensor = false;
#ifndef Q_OS_WIN
    QStringList candidates;
    for (int i = 0; i <= 9; ++i) {
        candidates << QString("/sys/class/thermal/thermal_zone%1/temp").arg(i);
    }
    for (int h = 0; h <= 9; ++h) {
        for (int t = 1; t <= 4; ++t) {
            candidates << QString("/sys/class/hwmon/hwmon%1/temp%2_input").arg(h).arg(t);
        }
    }
    for (const QString &path : candidates) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            bool ok = false;
            int milliC = QString::fromUtf8(f.readAll()).trimmed().toInt(&ok);
            f.close();
            if (ok && milliC > 0 && milliC < 150000) {
                thermalSensorPath = path;
                hasThermalSensor = true;
                break;
            }
        }
    }
#endif
}

void MainWindow::updateProfileIndicator() {
    if (!lblTemp || hasThermalSensor) {
        return;
    }
    lastDisplayedProfile = currentProfile;
    lblTemp->setText(QString("P%1").arg(currentProfile));
}

void MainWindow::updateBoardTemp() {
#ifndef Q_OS_WIN
    if (!hasThermalSensor || thermalSensorPath.isEmpty()) {
        return;
    }
    QFile f(thermalSensorPath);
    if (f.open(QIODevice::ReadOnly)) {
        bool ok = false;
        int milliC = QString::fromUtf8(f.readAll()).trimmed().toInt(&ok);
        f.close();
        if (ok && milliC > 0) {
            QString tStr = QString("%1°C").arg(milliC / 1000);
            if (tStr != lastTempStr) {
                pendingTempStr = tStr;
                tempDirty = true;
                if (!isTouchQuietWindowActive()) {
                    flushPendingUiUpdates();
                }
            }
        }
    }
#endif
}

bool MainWindow::isTouchQuietWindowActive() const {
    if (touchActive) {
        return true;
    }
    if (touchReleaseTimer.isValid() && touchReleaseTimer.elapsed() < kTouchQuietMs) {
        return true;
    }
    return false;
}

bool MainWindow::queryKernelTouchDown() const {
#ifndef Q_OS_WIN
    if (touchFd < 0) {
        return false;
    }
    unsigned char keyBits[(KEY_MAX / 8) + 1];
    std::memset(keyBits, 0, sizeof(keyBits));
    if (::ioctl(touchFd, EVIOCGKEY(sizeof(keyBits)), keyBits) >= 0) {
        return (keyBits[BTN_TOUCH / 8] & (1 << (BTN_TOUCH % 8))) != 0;
    }
#endif
    return false;
}

void MainWindow::checkTouchWatchdog() {
#ifndef Q_OS_WIN
    if (!touchActive) {
        return;
    }
    if (!lastTouchEventTimer.isValid() || lastTouchEventTimer.elapsed() < kTouchWatchdogCheckMs) {
        return;
    }

    if (touchFd >= 0) {
        unsigned char keyBits[(KEY_MAX / 8) + 1];
        std::memset(keyBits, 0, sizeof(keyBits));
        if (::ioctl(touchFd, EVIOCGKEY(sizeof(keyBits)), keyBits) >= 0) {
            bool kernelDown = (keyBits[BTN_TOUCH / 8] & (1 << (BTN_TOUCH % 8))) != 0;
            if (kernelDown) {
                lastTouchEventTimer.restart();
                return;
            }
            touchActive = false;
            touchSampleCount = 0;
            touchSampleWriteIdx = 0;
            touchReleaseTimer.restart();
            return;
        }
    }

    if (lastTouchEventTimer.elapsed() >= kTouchWatchdogFallbackMs) {
        touchActive = false;
        touchSampleCount = 0;
        touchSampleWriteIdx = 0;
        touchReleaseTimer.restart();
    }
#endif
}

bool MainWindow::computeFilteredTouch(int &outX, int &outY) const {
    int count = qMin(touchSampleCount, kTouchSampleCap);
    if (count <= 0) {
        return false;
    }

    int xs[kTouchSampleCap];
    int ys[kTouchSampleCap];
    int oldest = (touchSampleWriteIdx - count + kTouchSampleCap) % kTouchSampleCap;
    for (int i = 0; i < count; ++i) {
        int slot = (oldest + i) % kTouchSampleCap;
        xs[i] = touchSamplesX[slot];
        ys[i] = touchSamplesY[slot];
    }

    // Si hay >= 2 muestras, descarta la última muestra de despegue ("tail drag").
    int usable = (count >= 2) ? (count - 1) : 1;
    outX = medianOfSmallArray(xs, usable);
    outY = medianOfSmallArray(ys, usable);
    return true;
}

void MainWindow::scheduleButtonFlash(FlashTarget target, int idx) {
    pendingFlashTarget = target;
    pendingFlashIndex = idx;
    flashPhase = FlashPhase::PendingOn;
}

void MainWindow::setFlashHighlight(FlashTarget target, int idx, bool on) {
    if (target == FlashTarget::AudioOut) {
        if (btnAudioOut) {
            btnAudioOut->setHighlighted(on);
        }
    } else if (target == FlashTarget::GridButton) {
        if (idx >= 0 && idx < screenButtons.size()) {
            screenButtons[idx]->setHighlighted(on);
        }
    }
}

void MainWindow::handleTouchTap(int rawX, int rawY) {
    const int calMinX = 240, calMaxX = 3860;
    const int calMinY = 240, calMaxY = 3860;

    int px = 480 - (((rawY - calMinY) * 480) / (calMaxY - calMinY));
    int py = 320 - (((rawX - calMinX) * 320) / (calMaxX - calMinX));
    px = qBound(0, px, 479);
    py = qBound(0, py, 319);

    if (btnAudioOut) {
        QPoint audioPos = btnAudioOut->mapTo(this, QPoint(0, 0));
        QRect audioRect = QRect(audioPos, btnAudioOut->size()).adjusted(-6, -10, 10, 10);
        if (audioRect.contains(px, py)) {
            scheduleButtonFlash(FlashTarget::AudioOut, 0);
            onAudioSwitchClicked();
            return;
        }
    }

    int bestIdx = -1;
    int bestDist2 = 0;
    for (int i = 0; i < screenButtons.size(); ++i) {
        DeckButton *btn = screenButtons[i];
        QPoint topLeft = btn->mapTo(this, QPoint(0, 0));
        QRect btnRect = QRect(topLeft, btn->size()).adjusted(-10, -10, 10, 10);
        if (btnRect.contains(px, py)) {
            int dx2 = (2 * px) - (2 * topLeft.x() + btn->width());
            int dy2 = (2 * py) - (2 * topLeft.y() + btn->height());
            int dist2 = (dx2 * dx2) + (dy2 * dy2);
            if (bestIdx < 0 || dist2 < bestDist2) {
                bestIdx = i;
                bestDist2 = dist2;
            }
        }
    }

    if (bestIdx >= 0) {
        scheduleButtonFlash(FlashTarget::GridButton, bestIdx);
        onScreenButtonClicked(bestIdx + 1);
    }
}

void MainWindow::initTouchAndConsole() {
#ifndef Q_OS_WIN
    ttyFd = ::open("/dev/tty0", O_RDWR | O_NONBLOCK);
    if (ttyFd >= 0) {
        ::ioctl(ttyFd, KDSETMODE, KD_GRAPHICS);
    }

    for (int idx = 0; idx <= 5; ++idx) {
        std::string devPath = "/dev/input/event" + std::to_string(idx);
        int fd = ::open(devPath.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        char devName[256] = {0};
        ::ioctl(fd, EVIOCGNAME(sizeof(devName)), devName);
        std::string nameStr(devName);

        if (nameStr.find("ADS7846") != std::string::npos ||
            nameStr.find("ads7846") != std::string::npos ||
            nameStr.find("Touch") != std::string::npos) {
            touchFd = fd;
            std::printf("[OK] Tactil detectado en %s (%s)\n", devPath.c_str(), devName);
            std::fflush(stdout);
            break;
        }
        ::close(fd);
    }

    if (touchFd < 0) {
        touchFd = ::open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
    }
#endif
}

void MainWindow::onTouchActivated() {
    if (s_exitRequested.load()) {
        return;
    }
    readTouchNonBlocking();
}

void MainWindow::readTouchNonBlocking() {
#ifndef Q_OS_WIN
    if (touchFd < 0) return;

    struct input_event ev;
    bool hasTap = false;
    int tapX = 0;
    int tapY = 0;

    while (true) {
        ssize_t r = ::read(touchFd, &ev, sizeof(ev));
        if (r < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (touchNotifier) touchNotifier->setEnabled(false);
            ::close(touchFd);
            touchFd = -1;
            touchActive = false;
            break;
        }
        if (r != static_cast<ssize_t>(sizeof(ev))) {
            break;
        }

        if (ev.type == EV_ABS) {
            if (ev.code == ABS_X) rawTouchX = ev.value;
            else if (ev.code == ABS_Y) rawTouchY = ev.value;
            if (touchActive) {
                lastTouchEventTimer.restart();
            }
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            if (ev.value == 1) {
                touchActive = true;
                touchSampleCount = 0;
                touchSampleWriteIdx = 0;
                lastTouchEventTimer.restart();
            } else if (ev.value == 0) {
                int filteredX = 0;
                int filteredY = 0;
                bool validTap = computeFilteredTouch(filteredX, filteredY);

                touchActive = false;
                touchSampleCount = 0;
                touchSampleWriteIdx = 0;
                touchReleaseTimer.restart();
                lastTouchEventTimer.restart();

                if (validTap && (!touchDebounce.isValid() || touchDebounce.elapsed() >= kTouchDebounceMs)) {
                    touchDebounce.restart();
                    hasTap = true;
                    tapX = filteredX;
                    tapY = filteredY;
                }
            }
        } else if (ev.type == EV_SYN) {
            if (ev.code == SYN_DROPPED) {
                touchSampleCount = 0;
                touchSampleWriteIdx = 0;
                bool kernelDown = queryKernelTouchDown();
                if (!kernelDown && touchActive) {
                    touchReleaseTimer.restart();
                }
                touchActive = kernelDown;
                if (touchActive) {
                    lastTouchEventTimer.restart();
                }
            } else if (ev.code == SYN_REPORT) {
                if (touchActive &&
                    rawTouchX >= kTouchAdcMin && rawTouchX <= kTouchAdcMax &&
                    rawTouchY >= kTouchAdcMin && rawTouchY <= kTouchAdcMax) {
                    touchSamplesX[touchSampleWriteIdx] = rawTouchX;
                    touchSamplesY[touchSampleWriteIdx] = rawTouchY;
                    touchSampleWriteIdx = (touchSampleWriteIdx + 1) % kTouchSampleCap;
                    if (touchSampleCount < kTouchSampleCap) {
                        ++touchSampleCount;
                    }
                    lastTouchEventTimer.restart();
                }
            }
        }
    }

    if (hasTap) {
        handleTouchTap(tapX, tapY);
    }
#endif
}

void MainWindow::initGpio() {
#ifndef Q_OS_WIN
    for (int i = 0; i < 4; ++i) {
        int pins[3] = {encoders[i].pinClk, encoders[i].pinDt, encoders[i].pinSw};
        for (int p : pins) {
            std::string pinPath = "/sys/class/gpio/gpio" + std::to_string(p);
            std::string dirPath = pinPath + "/direction";
            if (::access(pinPath.c_str(), F_OK) != 0) {
                int expFd = ::open("/sys/class/gpio/export", O_WRONLY);
                if (expFd >= 0) {
                    std::string s = std::to_string(p);
                    if (::write(expFd, s.c_str(), s.size()) < 0) {}
                    ::close(expFd);
                }
                for (int retry = 0; retry < 5 && ::access(dirPath.c_str(), W_OK) != 0; ++retry) {
                    ::usleep(10000);
                }
            }
            int dirFd = ::open(dirPath.c_str(), O_WRONLY);
            if (dirFd >= 0) {
                if (::write(dirFd, "in", 2) < 0) {}
                ::close(dirFd);
            }
        }

        std::string pClk = "/sys/class/gpio/gpio" + std::to_string(encoders[i].pinClk) + "/value";
        std::string pDt  = "/sys/class/gpio/gpio" + std::to_string(encoders[i].pinDt)  + "/value";
        std::string pSw  = "/sys/class/gpio/gpio" + std::to_string(encoders[i].pinSw)  + "/value";

        encoders[i].fdClk = ::open(pClk.c_str(), O_RDONLY | O_NONBLOCK);
        encoders[i].fdDt  = ::open(pDt.c_str(),  O_RDONLY | O_NONBLOCK);
        encoders[i].fdSw  = ::open(pSw.c_str(),  O_RDONLY | O_NONBLOCK);

        int clkVal = readPinFd(encoders[i].fdClk);
        int swVal  = readPinFd(encoders[i].fdSw);
        if (clkVal != -1) encoders[i].lastClk = clkVal;
        if (swVal  != -1) encoders[i].lastSw  = swVal;
    }
#endif
}

void MainWindow::closeGpio() {
#ifndef Q_OS_WIN
    for (int i = 0; i < 4; ++i) {
        if (encoders[i].fdClk >= 0) {
            ::close(encoders[i].fdClk);
            encoders[i].fdClk = -1;
        }
        if (encoders[i].fdDt >= 0) {
            ::close(encoders[i].fdDt);
            encoders[i].fdDt = -1;
        }
        if (encoders[i].fdSw >= 0) {
            ::close(encoders[i].fdSw);
            encoders[i].fdSw = -1;
        }
    }
#endif
}

int MainWindow::readPinFd(int fd) {
#ifndef Q_OS_WIN
    if (fd < 0) return -1;
    char ch = 0;
    if (::pread(fd, &ch, 1, 0) == 1) {
        return (ch == '1') ? 1 : 0;
    }
#else
    Q_UNUSED(fd);
#endif
    return -1;
}

void MainWindow::sendSerial(const QString &data) {
#ifdef Q_OS_WIN
    if (serialPort && serialPort->isOpen()) {
        serialPort->write(data.toUtf8());
        serialPort->flush();
    }
#else
    QByteArray bytes = data.toUtf8();
    if (bytes.isEmpty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(txMutex);
    threadTxBuffer.append(bytes);
    if (threadTxBuffer.size() > kMaxTxBufferBytes) {
        int excess = threadTxBuffer.size() - kMaxTxBufferBytes;
        int nlIdx = threadTxBuffer.indexOf('\n', excess);
        if (nlIdx >= 0) {
            threadTxBuffer.remove(0, nlIdx + 1);
        } else {
            threadTxBuffer.clear();
        }
    }
#endif
}

void MainWindow::openSerialPosix() {
#ifndef Q_OS_WIN
    if (serialFd >= 0) return;

    int fd = ::open("/dev/ttyGS0", O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd >= 0) {
        struct termios tty;
        if (::tcgetattr(fd, &tty) == 0) {
            ::cfmakeraw(&tty);
            ::cfsetispeed(&tty, B115200);
            ::cfsetospeed(&tty, B115200);
            tty.c_cflag |= (CLOCAL | CREAD);
            ::tcsetattr(fd, TCSANOW, &tty);
        }
        serialFd = fd;
    }
#endif
}

void MainWindow::hardwareThreadLoop() {
#ifndef Q_OS_WIN
    char rxTemp[4096];
    QByteArray localTxBuffer;
    std::chrono::steady_clock::time_point localTxStartTime = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point lastReconnectAttempt =
        std::chrono::steady_clock::now() - std::chrono::milliseconds(kSerialReconnectMs * 2);

    while (keepRunning.load()) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

        for (int i = 0; i < 4; ++i) {
            int clk = readPinFd(encoders[i].fdClk);
            int dt  = readPinFd(encoders[i].fdDt);
            int sw  = readPinFd(encoders[i].fdSw);

            if (clk == -1 || dt == -1) continue;

            if (encoders[i].lastClk == 1 && clk == 0) {
                auto elapsedClkMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        now - encoders[i].lastClkEdgeTime)
                                        .count();
                if (elapsedClkMs >= kEncoderClkDebounceMs) {
                    encoders[i].lastClkEdgeTime = now;
                    int cur = encoders[i].value.load();
                    int nextVal = cur;
                    if (dt == 1) {
                        nextVal = qMin(100, cur + 2);
                        encoders[i].pendingDelta.fetch_add(1);
                    } else {
                        nextVal = qMax(0, cur - 2);
                        encoders[i].pendingDelta.fetch_sub(1);
                    }
                    if (nextVal != cur) {
                        encoders[i].value.store(nextVal);
                        encoders[i].dirty.store(true);
                    }
                }
            }
            encoders[i].lastClk = clk;

            if (sw != -1) {
                if (encoders[i].lastSw == 1 && sw == 0) {
                    auto elapsedSwMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                           now - encoders[i].lastSwEdgeTime)
                                           .count();
                    if (elapsedSwMs >= kEncoderSwDebounceMs) {
                        encoders[i].lastSwEdgeTime = now;
                        encoders[i].pendingMute.store(true);
                    }
                }
                encoders[i].lastSw = sw;
            }
        }

        {
            std::lock_guard<std::mutex> lock(txMutex);
            if (!threadTxBuffer.isEmpty()) {
                if (localTxBuffer.isEmpty()) {
                    localTxStartTime = now;
                }
                localTxBuffer.append(threadTxBuffer);
                threadTxBuffer.clear();
                if (localTxBuffer.size() > kMaxTxBufferBytes) {
                    int excess = localTxBuffer.size() - kMaxTxBufferBytes;
                    int nlIdx = localTxBuffer.indexOf('\n', excess);
                    if (nlIdx >= 0) {
                        localTxBuffer.remove(0, nlIdx + 1);
                    } else {
                        localTxBuffer.clear();
                    }
                }
            }
        }

        if (!localTxBuffer.isEmpty()) {
            auto txAgeMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               now - localTxStartTime)
                               .count();
            if (txAgeMs >= kTxStaleDropMs) {
                localTxBuffer.clear();
            }
        }

        if (serialFd < 0) {
            auto sinceReconnectMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        now - lastReconnectAttempt)
                                        .count();
            if (sinceReconnectMs >= kSerialReconnectMs) {
                lastReconnectAttempt = now;
                openSerialPosix();
                if (serialFd >= 0) {
                    localTxBuffer.prepend("DEVICE:STREAMDECK_OK\r\n");
                    localTxStartTime = now;
                }
            }
        }

        if (serialFd >= 0) {
            struct pollfd pfd;
            pfd.fd = serialFd;
            pfd.events = POLLIN | (!localTxBuffer.isEmpty() ? POLLOUT : 0);
            pfd.revents = 0;

            int pr = ::poll(&pfd, 1, 0);
            if (pr < 0) {
                if (errno != EINTR) {
                    ::close(serialFd);
                    serialFd = -1;
                    localTxBuffer.clear();
                }
            } else if (pr > 0) {
                bool closeNeeded = false;

                if (pfd.revents & POLLIN) {
                    while (true) {
                        ssize_t n = ::read(serialFd, rxTemp, sizeof(rxTemp));
                        if (n > 0) {
                            std::lock_guard<std::mutex> lock(rxMutex);
                            if (threadRxBuffer.size() < kMaxRxBufferBytes) {
                                int space = kMaxRxBufferBytes - threadRxBuffer.size();
                                int toAppend = qMin(static_cast<int>(n), space);
                                threadRxBuffer.append(rxTemp, toAppend);
                            }
                        } else if (n == 0) {
                            closeNeeded = true;
                            break;
                        } else {
                            if (errno == EINTR) continue;
                            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                            closeNeeded = true;
                            break;
                        }
                    }
                }

                if (!closeNeeded && (pfd.revents & POLLOUT) && !localTxBuffer.isEmpty()) {
                    ssize_t wn = ::write(serialFd, localTxBuffer.constData(),
                                         static_cast<size_t>(localTxBuffer.size()));
                    if (wn > 0) {
                        localTxBuffer.remove(0, static_cast<int>(wn));
                        localTxStartTime = now;
                    } else if (wn < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                        closeNeeded = true;
                    }
                }

                if (closeNeeded || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                    ::close(serialFd);
                    serialFd = -1;
                    localTxBuffer.clear();
                }
            }
        }

        ::usleep(1500);
    }
#endif
}

void MainWindow::pollHardwareEvents() {
    if (s_exitRequested.load()) {
        QCoreApplication::quit();
        return;
    }

#ifdef Q_OS_WIN
    while (serialPort && serialPort->canReadLine()) {
        QString line = QString::fromUtf8(serialPort->readLine()).trimmed();
        if (!line.isEmpty()) {
            processIncomingLine(line);
        }
    }
    flushPendingUiUpdates();
#else
    readTouchNonBlocking();
    checkTouchWatchdog();

    for (int i = 0; i < 4; ++i) {
        int delta = encoders[i].pendingDelta.exchange(0);
        if (delta > 0) {
            for (int s = 0; s < qMin(delta, 5); ++s) {
                sendSerial(QString("ENC%1:UP\r\n").arg(i + 1));
            }
        } else if (delta < 0) {
            for (int s = 0; s < qMin(-delta, 5); ++s) {
                sendSerial(QString("ENC%1:DOWN\r\n").arg(i + 1));
            }
        }

        if (encoders[i].pendingMute.exchange(false)) {
            sendSerial(QString("ENC%1:MUTE\r\n").arg(i + 1));
        }

        if (encoders[i].dirty.exchange(false)) {
            encoderBarDirty[i] = true;
        }
    }

    {
        std::lock_guard<std::mutex> lock(rxMutex);
        if (!threadRxBuffer.isEmpty()) {
            serialRxBuffer.append(threadRxBuffer);
            threadRxBuffer.clear();
        }
    }

    int lineStart = 0;
    while (true) {
        int nlIdx = serialRxBuffer.indexOf('\n', lineStart);
        if (nlIdx < 0) break;
        QString line = QString::fromUtf8(serialRxBuffer.constData() + lineStart, nlIdx - lineStart).trimmed();
        if (!line.isEmpty()) {
            processIncomingLine(line);
        }
        lineStart = nlIdx + 1;
    }
    if (lineStart > 0) {
        serialRxBuffer.remove(0, lineStart);
    }
    if (serialRxBuffer.size() > kMaxLineBufferBytes) {
        serialRxBuffer.clear();
    }

    if (!isTouchQuietWindowActive()) {
        flushPendingUiUpdates();
    }
#endif
}

void MainWindow::flushPendingUiUpdates() {
    int pIdx = qBound(0, currentProfile - 1, 2);

    if (!hasThermalSensor && currentProfile != lastDisplayedProfile) {
        updateProfileIndicator();
    }

    if (profileReloadPending) {
        profileReloadPending = false;
        for (int idx = 0; idx < screenButtons.size() && idx < 8; ++idx) {
            btnUiDirty[idx] = false;
            renderButtonSlot(idx, profileBtnTitles[pIdx][idx]);
        }
        for (int idx = 0; idx < 4; ++idx) {
            encUiDirty[idx] = false;
            renderEncoderSlot(idx, profileEncKeys[pIdx][idx]);
        }
    } else {
        for (int idx = 0; idx < 8; ++idx) {
            if (btnUiDirty[idx]) {
                btnUiDirty[idx] = false;
                renderButtonSlot(idx, profileBtnTitles[pIdx][idx]);
            }
        }
        for (int idx = 0; idx < 4; ++idx) {
            if (encUiDirty[idx]) {
                encUiDirty[idx] = false;
                renderEncoderSlot(idx, profileEncKeys[pIdx][idx]);
            }
        }
    }

    for (int i = 0; i < 4; ++i) {
        if (encoderBarDirty[i]) {
            encoderBarDirty[i] = false;
            int val = encoders[i].value.load();
            if (progEncs[i] && progEncs[i]->value() != val) {
                progEncs[i]->setValue(val);
            }
        }
    }

    if (micIconsDirty) {
        micIconsDirty = false;
        if (micStatusWidget) {
            micStatusWidget->setIcons(micOnPixmap20, micMutePixmap20);
        }
    }

    if (telemetryDirty) {
        telemetryDirty = false;
        if (!pendingClockStr.isEmpty() && pendingClockStr != lastClockStr) {
            lastClockStr = pendingClockStr;
            if (lblClock) lblClock->setText(lastClockStr);
        }

        if (pendingMicVol != lastMicVol || pendingMicMuted != lastMicMuted) {
            lastMicVol = pendingMicVol;
            lastMicMuted = pendingMicMuted;
            if (micStatusWidget) micStatusWidget->setMicState(lastMicVol, lastMicMuted);
        }

        if (!pendingAudioOutStr.isEmpty() && pendingAudioOutStr != lastAudioOutStr) {
            lastAudioOutStr = pendingAudioOutStr;
            if (btnAudioOut) btnAudioOut->setDisplayLabel(lastAudioOutStr);
        }

        if (!pendingCpuRamStr.isEmpty() && pendingCpuRamStr != lastCpuRamStr) {
            if (!cpuRamThrottleTimer.isValid() ||
                cpuRamThrottleTimer.elapsed() >= kCpuRamMinIntervalMs) {
                lastCpuRamStr = pendingCpuRamStr;
                if (lblCpuRam) lblCpuRam->setText(lastCpuRamStr);
                cpuRamThrottleTimer.restart();
            } else {
                telemetryDirty = true;
            }
        }
    }

    if (tempDirty && hasThermalSensor) {
        tempDirty = false;
        if (!pendingTempStr.isEmpty() && pendingTempStr != lastTempStr) {
            lastTempStr = pendingTempStr;
            if (lblTemp) lblTemp->setText(lastTempStr);
        }
    }

    if (flashPhase == FlashPhase::PendingOn) {
        if (activeFlashTarget != FlashTarget::None &&
            (activeFlashTarget != pendingFlashTarget || activeFlashIndex != pendingFlashIndex)) {
            setFlashHighlight(activeFlashTarget, activeFlashIndex, false);
        }
        setFlashHighlight(pendingFlashTarget, pendingFlashIndex, true);
        activeFlashTarget = pendingFlashTarget;
        activeFlashIndex = pendingFlashIndex;
        pendingFlashTarget = FlashTarget::None;
        pendingFlashIndex = -1;
        flashPhase = FlashPhase::Active;
        flashHoldTimer.restart();
    } else if (flashPhase == FlashPhase::Active) {
        if (flashHoldTimer.isValid() && flashHoldTimer.elapsed() >= kFlashHoldMs) {
            setFlashHighlight(activeFlashTarget, activeFlashIndex, false);
            activeFlashTarget = FlashTarget::None;
            activeFlashIndex = -1;
            flashPhase = FlashPhase::Idle;
        }
    }
}

void MainWindow::initSerialPort() {
#ifdef Q_OS_WIN
    serialPort = new QSerialPort(this);
    serialPort->setPortName("COM5");
    serialPort->setBaudRate(QSerialPort::Baud115200);
    if (serialPort->open(QIODevice::ReadWrite)) {
        connect(serialPort, &QSerialPort::readyRead, this, &MainWindow::pollHardwareEvents);
        sendSerial("DEVICE:STREAMDECK_OK\r\n");
    }
#endif
}

// ============================================================================
// Canal TCP dedicado para íconos (puerto 5555)
// ============================================================================

void MainWindow::initIconTcpServer() {
    iconTcpServer = new QTcpServer(this);
    connect(iconTcpServer, &QTcpServer::newConnection, this, &MainWindow::onIconClientConnected);
    if (iconTcpServer->listen(QHostAddress::AnyIPv4, kIconTcpPort)) {
        std::printf("[OK] Servidor TCP de iconos escuchando en puerto %u\n",
                    static_cast<unsigned>(kIconTcpPort));
    } else {
        std::printf("[WARN] No se pudo iniciar servidor TCP en puerto %u: %s\n",
                    static_cast<unsigned>(kIconTcpPort),
                    iconTcpServer->errorString().toUtf8().constData());
    }
    std::fflush(stdout);
}

void MainWindow::onIconClientConnected() {
    while (iconTcpServer && iconTcpServer->hasPendingConnections()) {
        QTcpSocket *sock = iconTcpServer->nextPendingConnection();
        if (!sock) continue;

        if (tcpClientBuffers.size() >= kMaxTcpClients) {
            sock->abort();
            sock->deleteLater();
            continue;
        }

        tcpClientBuffers.insert(sock, QByteArray());
        connect(sock, &QTcpSocket::readyRead, this, &MainWindow::onIconClientReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &MainWindow::onIconClientDisconnected);
    }
}

void MainWindow::onIconClientDisconnected() {
    QTcpSocket *sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;
    tcpClientBuffers.remove(sock);
    sock->deleteLater();
}

void MainWindow::onIconClientReadyRead() {
    QTcpSocket *sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock || !tcpClientBuffers.contains(sock)) return;

    QByteArray &buf = tcpClientBuffers[sock];
    buf.append(sock->readAll());
    if (buf.size() > kMaxTcpRecvBufferBytes) {
        buf.clear();
        sock->abort();
        return;
    }

    while (true) {
        if (buf.size() < 8) {
            break;
        }
        if (buf[0] != 'S' || buf[1] != 'D' || buf[2] != 'I' || buf[3] != 'C') {
            buf.clear();
            sock->abort();
            return;
        }

        char type = buf[4];
        int id = static_cast<unsigned char>(buf[5]);
        quint16 nameLen =
            (static_cast<quint16>(static_cast<unsigned char>(buf[6])) << 8) |
             static_cast<quint16>(static_cast<unsigned char>(buf[7]));

        if ((type != 'B' && type != 'E') || nameLen > kMaxTcpNameBytes) {
            buf.clear();
            sock->abort();
            return;
        }

        int pngLenOffset = 8 + static_cast<int>(nameLen);
        if (buf.size() < pngLenOffset + 4) {
            break;
        }

        quint32 pngLen =
            (static_cast<quint32>(static_cast<unsigned char>(buf[pngLenOffset]))     << 24) |
            (static_cast<quint32>(static_cast<unsigned char>(buf[pngLenOffset + 1])) << 16) |
            (static_cast<quint32>(static_cast<unsigned char>(buf[pngLenOffset + 2])) <<  8) |
             static_cast<quint32>(static_cast<unsigned char>(buf[pngLenOffset + 3]));

        if (pngLen == 0 || pngLen > kMaxTcpPngBytes) {
            buf.clear();
            sock->abort();
            return;
        }

        int totalLen = pngLenOffset + 4 + static_cast<int>(pngLen);
        if (buf.size() < totalLen) {
            break;
        }

        QString rawName = QString::fromUtf8(buf.constData() + 8, static_cast<int>(nameLen));
        QByteArray pngBytes = buf.mid(pngLenOffset + 4, static_cast<int>(pngLen));
        buf.remove(0, totalLen);

        handleIncomingTcpIcon(type, id, rawName, pngBytes);
    }
}

void MainWindow::handleIncomingTcpIcon(char type, int id, const QString &rawName, const QByteArray &pngBytes) {
    QImage img;
    if (!img.loadFromData(pngBytes)) {
        return;
    }

    QImage img55 = img;
    if (img55.width() != 55 || img55.height() != 55) {
        img55 = img55.scaled(55, 55, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img55.format() != QImage::Format_ARGB32_Premultiplied) {
        img55 = img55.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    QImage img38 = img;
    if (img38.width() != 38 || img38.height() != 38) {
        img38 = img38.scaled(38, 38, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img38.format() != QImage::Format_ARGB32_Premultiplied) {
        img38 = img38.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    QPixmap pix55 = QPixmap::fromImage(img55);
    QPixmap pix38 = QPixmap::fromImage(img38);

    QString trimmed = rawName.trimmed();
    QString clean;
    if (trimmed == "VOL_GENERAL") clean = "vol";
    else if (trimmed == "VOL_MIC") clean = "mic";
    else if (trimmed == "BRIGHTNESS") clean = "brightness";
    else if (trimmed == "ZOOM") clean = "zoom";
    else clean = sanitizeName(trimmed);

    if (clean.isEmpty()) {
        clean = QString("icon_%1_%2").arg(type == 'B' ? "btn" : "enc").arg(id);
    }

    QString absPath = QCoreApplication::applicationDirPath() + "/icons/" + clean + ".png";
    iconIndexCache.insert(clean, absPath);
    ramPixmapCache.insert(QString("%1_55").arg(absPath), pix55);
    ramPixmapCache.insert(QString("%1_38").arg(absPath), pix38);

    QImage img20;
    if (clean == "vol") {
        volPixmap38 = pix38;
    } else if (clean == "mic") {
        micPixmap38 = pix38;
        img20 = img.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        micOnPixmap20 = QPixmap::fromImage(img20);
        ramPixmapCache.insert(QString("%1_20").arg(absPath), micOnPixmap20);
        micIconsDirty = true;
    } else if (clean == "micmute" || clean == "mic_mute") {
        img20 = img.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        micMutePixmap20 = QPixmap::fromImage(img20);
        ramPixmapCache.insert(QString("%1_20").arg(absPath), micMutePixmap20);
        micIconsDirty = true;
    } else if (clean == "brightness") {
        brightnessPixmap38 = pix38;
    } else if (clean == "zoom") {
        zoomPixmap38 = pix38;
    }

    int pIdx = qBound(0, currentProfile - 1, 2);
    for (int i = 0; i < 8; ++i) {
        const QString &btnTitle = profileBtnTitles[pIdx][i];
        if (btnTitle.isEmpty()) continue;
        if (sanitizeName(btnTitle) == clean || findLocalIcon(btnTitle) == absPath) {
            currentBtnRenderKey[i].clear();
            btnUiDirty[i] = true;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const QString ek = profileEncKeys[pIdx][i].trimmed();
        if (ek.isEmpty()) continue;
        bool matchesSys = (ek == "VOL_GENERAL" && clean == "vol") ||
                          (ek == "VOL_MIC" && clean == "mic") ||
                          (ek == "BRIGHTNESS" && clean == "brightness") ||
                          (ek == "ZOOM" && clean == "zoom");
        if (matchesSys || ek == trimmed || sanitizeName(ek) == clean || findLocalIcon(ek) == absPath) {
            currentEncRenderKey[i].clear();
            encUiDirty[i] = true;
        }
    }

    (void)type;
    (void)id;

    enqueueIconDiskSave(absPath, pngBytes);

    std::printf("[TCP] Icono aplicado: %s.png (tipo=%c, id=%d)\n",
                clean.toUtf8().constData(), type, id);
    std::fflush(stdout);

    if (!isTouchQuietWindowActive()) {
        flushPendingUiUpdates();
    }
}

void MainWindow::enqueueIconDiskSave(const QString &absPath, const QByteArray &pngBytes) {
    for (int i = 0; i < pendingIconSaves.size(); ++i) {
        if (pendingIconSaves[i].absPath == absPath) {
            pendingIconSaves[i].pngBytes = pngBytes;
            if (saveDiskTimer && !saveDiskTimer->isActive()) {
                saveDiskTimer->start(200);
            }
            return;
        }
    }
    PendingIconSave item;
    item.absPath = absPath;
    item.pngBytes = pngBytes;
    pendingIconSaves.enqueue(item);
    if (saveDiskTimer && !saveDiskTimer->isActive()) {
        saveDiskTimer->start(200);
    }
}

void MainWindow::saveRawFileAtomic(const QString &path, const QByteArray &data) {
    QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return;
    }
    if (!file.commit()) {
        return;
    }

#ifndef Q_OS_WIN
    struct stat dirSt;
    QByteArray dirBytes = QCoreApplication::applicationDirPath().toLocal8Bit();
    QByteArray fileBytes = path.toLocal8Bit();
    if (::stat(dirBytes.constData(), &dirSt) == 0) {
        if (::chown(fileBytes.constData(), dirSt.st_uid, dirSt.st_gid) < 0) {}
    }
    ::chmod(fileBytes.constData(), 0664);
#endif
}

void MainWindow::onScreenButtonClicked(int id) {
    sendSerial(QString("BTN:%1\r\n").arg(id));
}

void MainWindow::onAudioSwitchClicked() {
    sendSerial("AUDIO:NEXT\r\n");
}

QString MainWindow::sanitizeName(const QString &raw) const {
    QString s = raw.toLower().trimmed();
    s.remove(".exe");
    s.remove(".lnk");
    QString out;
    for (QChar c : s) {
        if (c.isLetterOrNumber()) out.append(c);
    }
    if (out == "visualstudiocode") return "vscode";
    if (out == "youtubemusic") return "ytmusic";
    if (out == "youtube") return "yt";
    if (out == "msedge" || out == "microsoftedge") return "edge";
    return out;
}

QPixmap MainWindow::createFallbackMicPixmap(int size, bool muted) const {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal s = static_cast<qreal>(size);
    const QColor col = muted ? QColor("#ff4c4c") : QColor("#f0f0f0");
    const qreal lw = qMax(1.6, s * 0.09);

    p.setBrush(col);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(s * 0.375, s * 0.14, s * 0.25, s * 0.42), s * 0.125, s * 0.125);

    QPen pen(col, lw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(s * 0.25, s * 0.28, s * 0.50, s * 0.40), 0, -180 * 16);
    p.drawLine(QPointF(s * 0.50, s * 0.68), QPointF(s * 0.50, s * 0.84));
    p.drawLine(QPointF(s * 0.33, s * 0.84), QPointF(s * 0.67, s * 0.84));

    if (muted) {
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.setPen(QPen(Qt::transparent, lw * 2.1, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(s * 0.18, s * 0.82), QPointF(s * 0.82, s * 0.18));

        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(QPen(col, lw * 1.15, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(s * 0.18, s * 0.82), QPointF(s * 0.82, s * 0.18));
    }

    return QPixmap::fromImage(img);
}

QPixmap MainWindow::createFallbackZoomPixmap(int size) const {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal s = static_cast<qreal>(size);
    const qreal lw = qMax(2.0, s * 0.105);
    p.setPen(QPen(QColor("#f0f0f0"), lw, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(s * 0.17, s * 0.17, s * 0.45, s * 0.45));
    p.drawLine(QPointF(s * 0.56, s * 0.56), QPointF(s * 0.82, s * 0.82));

    return QPixmap::fromImage(img);
}

QPixmap MainWindow::createFallbackBrightnessPixmap(int size) const {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal s = static_cast<qreal>(size);
    const qreal cx = s * 0.5;
    const qreal cy = s * 0.5;
    const qreal lw = qMax(1.8, s * 0.08);
    const QColor col("#f0f0f0");

    p.setPen(QPen(col, lw, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(col);
    const qreal coreR = s * 0.18;
    p.drawEllipse(QPointF(cx, cy), coreR, coreR);

    const qreal rInner = s * 0.28;
    const qreal rOuter = s * 0.41;
    for (int i = 0; i < 8; ++i) {
        const double ang = static_cast<double>(i) * (3.14159265358979323846 / 4.0);
        const qreal dx = static_cast<qreal>(std::cos(ang));
        const qreal dy = static_cast<qreal>(std::sin(ang));
        p.drawLine(QPointF(cx + dx * rInner, cy + dy * rInner),
                   QPointF(cx + dx * rOuter, cy + dy * rOuter));
    }

    return QPixmap::fromImage(img);
}

QPixmap MainWindow::createFallbackVolPixmap(int size) const {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal s = static_cast<qreal>(size);
    const QColor col("#f0f0f0");
    const qreal lw = qMax(1.8, s * 0.08);

    QPainterPath cone;
    cone.moveTo(s * 0.16, s * 0.38);
    cone.lineTo(s * 0.32, s * 0.38);
    cone.lineTo(s * 0.52, s * 0.20);
    cone.lineTo(s * 0.52, s * 0.80);
    cone.lineTo(s * 0.32, s * 0.62);
    cone.lineTo(s * 0.16, s * 0.62);
    cone.closeSubpath();

    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawPath(cone);

    p.setPen(QPen(col, lw, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(s * 0.46, s * 0.33, s * 0.22, s * 0.34), -50 * 16, 100 * 16);
    p.drawArc(QRectF(s * 0.48, s * 0.22, s * 0.36, s * 0.56), -55 * 16, 110 * 16);

    return QPixmap::fromImage(img);
}

QPixmap MainWindow::loadSystemPixmap(const QStringList &candidateFiles, int size) {
    QString appPath = QCoreApplication::applicationDirPath();
    QStringList searchDirs;
    searchDirs << (appPath + "/icons") << appPath;

    for (const QString &dirPath : searchDirs) {
        for (const QString &fname : candidateFiles) {
            QString fullPath = dirPath + "/" + fname;
            if (QFileInfo::exists(fullPath)) {
                QPixmap pix = loadAnyImage(fullPath, size);
                if (!pix.isNull()) {
                    return pix;
                }
            }
        }
    }
    return QPixmap();
}

void MainWindow::rebuildIconCache() {
    iconIndexCache.clear();
    ramPixmapCache.clear();

    QString appPath = QCoreApplication::applicationDirPath();
    QString iconsDir = appPath + "/icons";
    QDir dir(iconsDir);

    // Cargar primero formatos secundarios y al final .png (escritos por TCP tienen prioridad)
    QFileInfoList list = dir.entryInfoList(QStringList() << "*.jpg" << "*.webp", QDir::Files, QDir::Name);
    list.append(dir.entryInfoList(QStringList() << "*.png", QDir::Files, QDir::Name));

    for (const QFileInfo &fi : list) {
        QString key = sanitizeName(fi.completeBaseName());
        if (key.isEmpty()) continue;

        QString absPath = fi.absoluteFilePath();
        QPixmap pix55 = loadAnyImage(absPath, 55);
        if (!pix55.isNull()) {
            iconIndexCache.insert(key, absPath);
            loadAnyImage(absPath, 38);
        }
    }

    volPixmap38 = loadSystemPixmap(QStringList() << "vol.png", 38);
    if (volPixmap38.isNull()) {
        volPixmap38 = createFallbackVolPixmap(38);
    }

    micPixmap38 = loadSystemPixmap(QStringList() << "mic.png", 38);
    if (micPixmap38.isNull()) {
        micPixmap38 = createFallbackMicPixmap(38, false);
    }

    brightnessPixmap38 = loadSystemPixmap(QStringList() << "brightness.png", 38);
    if (brightnessPixmap38.isNull()) {
        brightnessPixmap38 = createFallbackBrightnessPixmap(38);
    }

    zoomPixmap38 = loadSystemPixmap(QStringList() << "zoom.png", 38);
    if (zoomPixmap38.isNull()) {
        zoomPixmap38 = createFallbackZoomPixmap(38);
    }

    micOnPixmap20 = loadSystemPixmap(QStringList() << "mic.png", 20);
    if (micOnPixmap20.isNull()) {
        micOnPixmap20 = createFallbackMicPixmap(20, false);
    }

    micMutePixmap20 = loadSystemPixmap(QStringList() << "micmute.png" << "mic_mute.png", 20);
    if (micMutePixmap20.isNull()) {
        micMutePixmap20 = createFallbackMicPixmap(20, true);
    }

    std::printf("[OK] %d iconos pre-cargados en RAM (0 ms al cambiar/borrar)\n",
                static_cast<int>(iconIndexCache.size()));
    std::fflush(stdout);
}

QString MainWindow::findLocalIcon(const QString &rawName) const {
    QString clean = sanitizeName(rawName);
    if (clean.isEmpty()) return QString();

    if (iconIndexCache.contains(clean)) {
        return iconIndexCache.value(clean);
    }

    QString bestContainedKey;
    QString bestContainedPath;
    QString bestContainerKey;
    QString bestContainerPath;

    for (auto it = iconIndexCache.constBegin(); it != iconIndexCache.constEnd(); ++it) {
        const QString &key = it.key();
        if (key.length() < 3) continue;

        if (clean.contains(key)) {
            if (bestContainedPath.isEmpty() ||
                key.length() > bestContainedKey.length() ||
                (key.length() == bestContainedKey.length() && key < bestContainedKey)) {
                bestContainedKey = key;
                bestContainedPath = it.value();
            }
        } else if (clean.length() >= 3 && key.contains(clean)) {
            if (bestContainerPath.isEmpty() ||
                key.length() < bestContainerKey.length() ||
                (key.length() == bestContainerKey.length() && key < bestContainerKey)) {
                bestContainerKey = key;
                bestContainerPath = it.value();
            }
        }
    }

    if (!bestContainedPath.isEmpty()) {
        return bestContainedPath;
    }
    return bestContainerPath;
}

QPixmap MainWindow::loadAnyImage(const QString &filePath, int size) {
    QString cacheKey = QString("%1_%2").arg(filePath).arg(size);
    if (ramPixmapCache.contains(cacheKey)) {
        return ramPixmapCache.value(cacheKey);
    }

    QImageReader reader(filePath);
    reader.setDecideFormatFromContent(true);
    QImage img = reader.read();
    if (img.isNull()) return QPixmap();

    if (img.width() != size || img.height() != size) {
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img.format() != QImage::Format_ARGB32_Premultiplied) {
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    QPixmap pix = QPixmap::fromImage(img);
    ramPixmapCache.insert(cacheKey, pix);
    return pix;
}

void MainWindow::loadProfilesIni() {
    for (int p = 0; p < 3; ++p) {
        for (int b = 0; b < 8; ++b) profileBtnTitles[p][b].clear();
        for (int e = 0; e < 4; ++e) profileEncKeys[p][e].clear();
    }

    QString iniPath = QCoreApplication::applicationDirPath() + "/profiles_hw.ini";
    QFile file(iniPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    int curProf = -1;
    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[') && line.endsWith(']')) {
            QString group = line.mid(1, line.size() - 2).trimmed();
            if (group == "Profile_1") curProf = 0;
            else if (group == "Profile_2") curProf = 1;
            else if (group == "Profile_3") curProf = 2;
            else curProf = -1;
            continue;
        }
        if (curProf < 0) continue;

        int eqIdx = line.indexOf('=');
        if (eqIdx <= 0) continue;

        QString key = line.left(eqIdx).trimmed();
        QString val = unquoteIniValue(line.mid(eqIdx + 1));

        if (key.startsWith("btn_")) {
            bool ok = false;
            int idx = key.mid(4).toInt(&ok) - 1;
            if (ok && idx >= 0 && idx < 8) {
                profileBtnTitles[curProf][idx] = val;
            }
        } else if (key.startsWith("enc_")) {
            bool ok = false;
            int idx = key.mid(4).toInt(&ok) - 1;
            if (ok && idx >= 0 && idx < 4) {
                profileEncKeys[curProf][idx] = val;
            }
        }
    }
    file.close();
}

void MainWindow::saveProfilesIni() {
    QString appDir = QCoreApplication::applicationDirPath();
    QString iniPath = appDir + "/profiles_hw.ini";

    QString out;
    out.reserve(512);
    for (int p = 0; p < 3; ++p) {
        out += QString("[Profile_%1]\n").arg(p + 1);
        for (int b = 0; b < 8; ++b) {
            out += QString("btn_%1=%2\n").arg(b + 1).arg(formatIniValue(profileBtnTitles[p][b]));
        }
        for (int e = 0; e < 4; ++e) {
            out += QString("enc_%1=%2\n").arg(e + 1).arg(formatIniValue(profileEncKeys[p][e]));
        }
        if (p < 2) out += '\n';
    }

    saveRawFileAtomic(iniPath, out.toUtf8());
}

void MainWindow::processNextDiskSave() {
    if (isTouchQuietWindowActive()) {
        if (saveDiskTimer) saveDiskTimer->start(100);
        return;
    }

    if (profileDiskDirty) {
        profileDiskDirty = false;
        saveProfilesIni();
    }

    if (!pendingIconSaves.isEmpty()) {
        PendingIconSave item = pendingIconSaves.dequeue();
        saveRawFileAtomic(item.absPath, item.pngBytes);
        if (!pendingIconSaves.isEmpty() && saveDiskTimer) {
            saveDiskTimer->start(50);
        }
    }
}

void MainWindow::renderButtonSlot(int idx, const QString &title) {
    if (idx < 0 || idx >= screenButtons.size() || idx >= 8) return;

    DeckButton *btn = screenButtons[idx];
    QString clean = sanitizeName(title);

    if (clean.isEmpty()) {
        if (currentBtnRenderKey[idx].isEmpty()) return;
        currentBtnRenderKey[idx].clear();
        btn->clearDisplay();
        return;
    }

    QString localIconPath = findLocalIcon(clean);
    QString cacheKey55 = !localIconPath.isEmpty() ? QString("%1_55").arg(localIconPath) : QString();
    if (!cacheKey55.isEmpty() && ramPixmapCache.contains(cacheKey55)) {
        QPixmap pix = ramPixmapCache.value(cacheKey55);
        QString targetKey = QString("ICO:%1:%2").arg(localIconPath).arg(pix.cacheKey());
        if (currentBtnRenderKey[idx] == targetKey) return;
        currentBtnRenderKey[idx] = targetKey;
        btn->setDisplayPixmap(pix);
        return;
    }

    QString fallback = formatFallbackLabel(title);
    QString targetKey = QString("TXT:%1").arg(fallback);
    if (currentBtnRenderKey[idx] == targetKey) return;

    currentBtnRenderKey[idx] = targetKey;
    btn->setDisplayLabel(fallback);
    std::printf("[INFO] Sin icono local en icons/ para '%s' (esperado: %s.png)\n",
                title.toUtf8().constData(), clean.toUtf8().constData());
    std::fflush(stdout);
}

void MainWindow::renderEncoderSlot(int idx, const QString &rawKey) {
    if (idx < 0 || idx >= 4 || !lblEncIcons[idx]) return;

    QLabel *targetLbl = lblEncIcons[idx];
    QString key = rawKey.trimmed();

    if (key == "VOL_GENERAL") {
        QString targetKey = QString("SYS_VOL:%1").arg(volPixmap38.cacheKey());
        if (currentEncRenderKey[idx] == targetKey) return;
        currentEncRenderKey[idx] = targetKey;
        targetLbl->setPixmap(volPixmap38);
        return;
    }

    if (key == "VOL_MIC") {
        QString targetKey = QString("SYS_MIC:%1").arg(micPixmap38.cacheKey());
        if (currentEncRenderKey[idx] == targetKey) return;
        currentEncRenderKey[idx] = targetKey;
        targetLbl->setPixmap(micPixmap38);
        return;
    }

    if (key == "BRIGHTNESS") {
        QString targetKey = QString("SYS_BRI:%1").arg(brightnessPixmap38.cacheKey());
        if (currentEncRenderKey[idx] == targetKey) return;
        currentEncRenderKey[idx] = targetKey;
        targetLbl->setPixmap(brightnessPixmap38);
        return;
    }

    if (key == "ZOOM") {
        QString targetKey = QString("SYS_ZOOM:%1").arg(zoomPixmap38.cacheKey());
        if (currentEncRenderKey[idx] == targetKey) return;
        currentEncRenderKey[idx] = targetKey;
        targetLbl->setPixmap(zoomPixmap38);
        return;
    }

    if (key.isEmpty() || key == "NONE") {
        if (currentEncRenderKey[idx] == "DEFAULT") return;
        currentEncRenderKey[idx] = "DEFAULT";
        targetLbl->setPixmap(QPixmap());
        targetLbl->setText(QString("App %1").arg(idx + 1));
        return;
    }

    QString localIconPath = findLocalIcon(key);
    QString cacheKey38 = !localIconPath.isEmpty() ? QString("%1_38").arg(localIconPath) : QString();
    if (!cacheKey38.isEmpty() && ramPixmapCache.contains(cacheKey38)) {
        QPixmap pix = ramPixmapCache.value(cacheKey38);
        QString targetKey = QString("ICO:%1:%2").arg(localIconPath).arg(pix.cacheKey());
        if (currentEncRenderKey[idx] == targetKey) return;
        currentEncRenderKey[idx] = targetKey;
        targetLbl->setPixmap(pix);
        return;
    }

    QString fallback = formatFallbackLabel(key);
    QString targetKey = QString("TXT:%1").arg(fallback);
    if (currentEncRenderKey[idx] == targetKey) return;
    currentEncRenderKey[idx] = targetKey;
    targetLbl->setPixmap(QPixmap());
    targetLbl->setText(fallback);
}

void MainWindow::processIncomingLine(const QString &line) {
    static const char *const kPrefixes[] = {
        "SET_BTN||",
        "SET_ENC||",
        "SET_PROFILE||",
        "SYS||"
    };

    int pos = 0;
    const int len = line.length();
    while (pos < len) {
        int nextIdx = -1;
        int searchFrom = pos + 4;
        if (searchFrom < len) {
            for (int k = 0; k < 4; ++k) {
                int found = line.indexOf(QLatin1String(kPrefixes[k]), searchFrom);
                if (found > pos && (nextIdx < 0 || found < nextIdx)) {
                    nextIdx = found;
                }
            }
        }

        if (nextIdx > pos) {
            QString cmd = line.mid(pos, nextIdx - pos).trimmed();
            if (!cmd.isEmpty()) {
                handleSingleCommand(cmd);
            }
            pos = nextIdx;
        } else {
            QString cmd = line.mid(pos).trimmed();
            if (!cmd.isEmpty()) {
                handleSingleCommand(cmd);
            }
            break;
        }
    }
}

void MainWindow::handleSingleCommand(const QString &cmd) {
    // Telemetría: SYS||HH:mm||MIC_VOL||MIC_MUTE||CPU||RAM||AUDIO_OUT
    if (cmd.startsWith("SYS||")) {
        QStringList parts = cmd.split("||");
        if (parts.size() >= 6) {
            pendingClockStr = parts[1];
            pendingMicVol = parts[2].toInt();
            pendingMicMuted = (parts[3].toInt() != 0);
            pendingCpuRamStr = QString("C:%1% R:%2%").arg(parts[4], parts[5]);
            QString audioOutStr = (parts.size() >= 7) ? parts[6].trimmed() : QString();
            if (!audioOutStr.isEmpty()) {
                pendingAudioOutStr = audioOutStr;
            }
            telemetryDirty = true;
        }
        return;
    }

    if (cmd.startsWith("SET_PROFILE||")) {
        int prof = cmd.mid(13).trimmed().toInt();
        if (prof >= 1 && prof <= 3 && prof != currentProfile) {
            currentProfile = prof;
            profileReloadPending = true;
        }
        return;
    }

    if (cmd.startsWith("ICON_")) {
        return;
    }

    if (cmd.startsWith("SET_BTN||")) {
        QStringList parts = cmd.split("||");
        if (parts.size() >= 3) {
            int id = parts[1].toInt();
            QString title = parts[2];
            if (id >= 1 && id <= 8) {
                int idx = id - 1;
                int pIdx = qBound(0, currentProfile - 1, 2);
                if (profileBtnTitles[pIdx][idx] != title) {
                    profileBtnTitles[pIdx][idx] = title;
                    profileDiskDirty = true;
                    if (saveDiskTimer) saveDiskTimer->start(500);
                }
                btnUiDirty[idx] = true;
            }
        }
        return;
    }

    if (cmd.startsWith("SET_ENC||")) {
        QStringList parts = cmd.split("||");
        if (parts.size() >= 3) {
            int encId = parts[1].toInt();
            QString data = parts[2].trimmed();
            if (encId >= 1 && encId <= 4) {
                int idx = encId - 1;
                int pIdx = qBound(0, currentProfile - 1, 2);
                if (profileEncKeys[pIdx][idx] != data) {
                    profileEncKeys[pIdx][idx] = data;
                    profileDiskDirty = true;
                    if (saveDiskTimer) saveDiskTimer->start(500);
                }
                encUiDirty[idx] = true;
            }
        }
    }
}

void MainWindow::applyStyles() {
    this->setStyleSheet(
        "QMainWindow { background-color: #121212; }"
        "#DisplayBar { background-color: #050505; border-top: 1px solid #2a2a2a; }"
        "QLabel[class=\"barText\"] { color: #cccccc; font-weight: bold; font-size: 12px; }"
        "QLabel[class=\"profileText\"] { color: #00b4d8; font-weight: bold; font-size: 12px; }"
        "QLabel[class=\"encIcon\"] { background-color: #1a1a1a; border: 1px solid #333333; border-radius: 6px; color: #555555; font-size: 10px; font-weight: bold; }"
        "QProgressBar[class=\"encProg\"] { border: 1px solid #333333; border-radius: 3px; background-color: #111111; }"
        "QProgressBar[class=\"encProg\"]::chunk { background-color: #00b4d8; border-radius: 2px; }"
    );
}
