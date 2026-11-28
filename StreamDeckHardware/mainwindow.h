#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <QTcpServer>
#include <QTcpSocket>
#include <QToolButton>
#include <QLabel>
#include <QProgressBar>
#include <QList>
#include <QHash>
#include <QQueue>
#include <QPixmap>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QElapsedTimer>
#include <QSocketNotifier>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>

class QPaintEvent;

class DeckButton : public QToolButton {
public:
    explicit DeckButton(bool compactStyle = false, QWidget *parent = nullptr);

    void setDisplayPixmap(const QPixmap &pix);
    void setDisplayLabel(const QString &text);
    void clearDisplay();
    void setHighlighted(bool on);
    bool isHighlighted() const { return m_highlighted; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_pixmap;
    QString m_label;
    bool m_highlighted;
    bool m_compactStyle;
};

class MicStatusWidget : public QWidget {
public:
    explicit MicStatusWidget(QWidget *parent = nullptr);

    void setIcons(const QPixmap &onPix, const QPixmap &mutePix);
    void setMicState(int volume, bool muted);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_iconOn;
    QPixmap m_iconMute;
    int m_volume;
    bool m_muted;
};

struct EncoderHw {
    int pinClk;
    int pinDt;
    int pinSw;
    int fdClk;
    int fdDt;
    int fdSw;
    int lastClk;
    int lastSw;
    std::atomic<int> value;
    std::atomic<int> pendingDelta;
    std::atomic<bool> pendingMute;
    std::atomic<bool> dirty;
    std::chrono::steady_clock::time_point lastClkEdgeTime;
    std::chrono::steady_clock::time_point lastSwEdgeTime;
    QProgressBar *progressBar;
};

struct PendingIconSave {
    QString absPath;
    QByteArray pngBytes;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    static void initSignalHandlers();
    static void cleanupSignalHandlers();
    static void cleanExit(int sig);
    static void clearFramebufferAndRestoreConsole();

private slots:
    void pollHardwareEvents();
    void onTouchActivated();
    void onUnixSignal();
    void onIconClientConnected();
    void onIconClientReadyRead();
    void onIconClientDisconnected();
    void processNextDiskSave();
    void onScreenButtonClicked(int id);
    void onAudioSwitchClicked();
    void updateBoardTemp();

private:
    enum class FlashTarget { None, GridButton, AudioOut };
    enum class FlashPhase { Idle, PendingOn, Active };

    void setupUI();
    void applyStyles();
    void initSerialPort();
    void openSerialPosix();
    void initIconTcpServer();
    void handleIncomingTcpIcon(char type, int id, const QString &rawName, const QByteArray &pngBytes);
    void enqueueIconDiskSave(const QString &absPath, const QByteArray &pngBytes);
    void saveRawFileAtomic(const QString &path, const QByteArray &data);
    void processIncomingLine(const QString &line);
    void handleSingleCommand(const QString &cmd);

    void rebuildIconCache();
    QString sanitizeName(const QString &raw) const;
    QString findLocalIcon(const QString &rawName) const;
    QPixmap loadAnyImage(const QString &filePath, int size);
    QPixmap loadSystemPixmap(const QStringList &candidateFiles, int size);
    QPixmap createFallbackMicPixmap(int size, bool muted) const;
    QPixmap createFallbackZoomPixmap(int size) const;
    QPixmap createFallbackBrightnessPixmap(int size) const;
    QPixmap createFallbackVolPixmap(int size) const;

    void detectThermalSensorPath();
    void updateProfileIndicator();

    void loadProfilesIni();
    void saveProfilesIni();
    void renderButtonSlot(int idx, const QString &title);
    void renderEncoderSlot(int idx, const QString &key);

    bool isTouchQuietWindowActive() const;
    bool queryKernelTouchDown() const;
    void checkTouchWatchdog();
    bool computeFilteredTouch(int &outX, int &outY) const;
    void handleTouchTap(int rawX, int rawY);
    void scheduleButtonFlash(FlashTarget target, int idx);
    void setFlashHighlight(FlashTarget target, int idx, bool on);
    void flushPendingUiUpdates();

    void initGpio();
    void closeGpio();
    int readPinFd(int fd);
    void hardwareThreadLoop();
    void initTouchAndConsole();
    void readTouchNonBlocking();
    void sendSerial(const QString &data);

    static std::atomic<bool> s_exitRequested;
    static std::atomic<int> s_signalCount;
    static int s_sigFd[2];
    static int ttyFd;

    QSerialPort *serialPort;
    int serialFd = -1;
    std::mutex rxMutex;
    QByteArray threadRxBuffer;
    QByteArray serialRxBuffer;
    std::mutex txMutex;
    QByteArray threadTxBuffer;

    QTcpServer *iconTcpServer = nullptr;
    QHash<QTcpSocket*, QByteArray> tcpClientBuffers;
    QQueue<PendingIconSave> pendingIconSaves;

    int currentProfile = 1;
    int lastDisplayedProfile = 0;
    QString profileBtnTitles[3][8];
    QString profileEncKeys[3][4];
    QString currentBtnRenderKey[8];
    QString currentEncRenderKey[4];
    bool profileDiskDirty = false;
    QTimer *saveDiskTimer = nullptr;

    QHash<QString, QString> iconIndexCache;
    QHash<QString, QPixmap> ramPixmapCache;
    QPixmap volPixmap38;
    QPixmap micPixmap38;
    QPixmap brightnessPixmap38;
    QPixmap zoomPixmap38;
    QPixmap micOnPixmap20;
    QPixmap micMutePixmap20;

    QList<DeckButton*> screenButtons;
    MicStatusWidget *micStatusWidget = nullptr;
    DeckButton *btnAudioOut = nullptr;
    QLabel *lblClock = nullptr;
    QLabel *lblTemp = nullptr;
    QLabel *lblCpuRam = nullptr;
    QLabel *lblEncIcons[4] = {nullptr, nullptr, nullptr, nullptr};
    QProgressBar *progEncs[4] = {nullptr, nullptr, nullptr, nullptr};
    QTimer *tempTimer = nullptr;
    QString thermalSensorPath;
    bool hasThermalSensor = false;

    bool profileReloadPending = false;
    bool btnUiDirty[8] = {false, false, false, false, false, false, false, false};
    bool encUiDirty[4] = {false, false, false, false};
    bool encoderBarDirty[4] = {false, false, false, false};
    bool telemetryDirty = false;
    bool tempDirty = false;
    bool micIconsDirty = false;

    QString pendingClockStr;
    QString lastClockStr;
    QString pendingCpuRamStr;
    QString lastCpuRamStr;
    QElapsedTimer cpuRamThrottleTimer;
    QString pendingAudioOutStr;
    QString lastAudioOutStr;
    QString pendingTempStr;
    QString lastTempStr;
    int pendingMicVol = 50;
    bool pendingMicMuted = false;
    int lastMicVol = 50;
    bool lastMicMuted = false;

    std::atomic<bool> keepRunning{false};
    std::thread hardwareWorker;
    QTimer *mainLoopTimer = nullptr;
    EncoderHw encoders[4];

    int touchFd = -1;
    QSocketNotifier *touchNotifier = nullptr;
    QSocketNotifier *sigNotifier = nullptr;
    int rawTouchX = 0;
    int rawTouchY = 0;
    int touchSamplesX[5] = {0, 0, 0, 0, 0};
    int touchSamplesY[5] = {0, 0, 0, 0, 0};
    int touchSampleWriteIdx = 0;
    int touchSampleCount = 0;
    bool touchActive = false;
    QElapsedTimer touchDebounce;
    QElapsedTimer touchReleaseTimer;
    QElapsedTimer lastTouchEventTimer;

    FlashTarget activeFlashTarget = FlashTarget::None;
    int activeFlashIndex = -1;
    FlashTarget pendingFlashTarget = FlashTarget::None;
    int pendingFlashIndex = -1;
    FlashPhase flashPhase = FlashPhase::Idle;
    QElapsedTimer flashHoldTimer;
};

#endif // MAINWINDOW_H
