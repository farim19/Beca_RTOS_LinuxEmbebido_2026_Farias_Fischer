#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QToolButton>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QComboBox>
#include <QTabWidget>
#include <QSerialPort>
#include <QTcpSocket>
#include <QTimer>
#include <QList>
#include <QQueue>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>

struct PendingTcpIcon {
    char type;
    quint8 id;
    QString name;
    QByteArray pngBytes;
};

class DeckButton : public QToolButton {
    Q_OBJECT
public:
    explicit DeckButton(int id, QWidget *parent = nullptr);
    int id;
    QString execPath;
    QString iconPath;

signals:
    void fileDropped(int id, const QString &filePath);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onDeckButtonClicked(int id);
    void onBrowseIconPath();
    void onSaveConfig();
    void onClearConfig();
    void refreshAudioApps();
    void onProfileChanged(int index);
    void onSaveProfileClicked();
    void ensureSerialConnected();
    void onSerialReadyRead();
    void sendSystemTelemetry();

    void onTcpSocketConnected();
    void onTcpSocketBytesWritten(qint64 bytes);
    void onTcpSocketError(QAbstractSocket::SocketError err);
    void onTcpConnectTimeout();
    void onTcpIdleClose();

private:
    void setupUI();
    void applyStyles();
    void initSerialPort();
    void initIconTcpClient();
    void sendEncoderIcon(int encoderId, QComboBox *cmb);
    void loadProfile(int profileNum, bool syncToDevice = true);
    void syncCurrentProfileToDevice();
    void syncCurrentProfileIconsOverTcp();
    void sendButtonIconOverTcp(DeckButton *btn);
    void sendEncoderIconOverTcp(int encoderId, QComboBox *cmb);
    void enqueueTcpImage(char type, int id, const QString &name, const QImage &img, int targetSize);
    void startNextTcpTransfer();
    QImage resolveButtonImage(DeckButton *btn, int targetSize) const;
    QImage resolveEncoderImage(QComboBox *cmb, int targetSize) const;
    QString findDebugIcon(const QString &rawName) const;
    QIcon loadIconSafe(const QString &filePath) const;

    DeckButton *currentSelectedButton;
    QSerialPort *serialPort;
    QTimer *serialReconnectTimer;
    QTimer *telemetryTimer;
    QList<DeckButton*> deckButtons;

    QTcpSocket *iconTcpSocket = nullptr;
    QTimer *tcpConnectTimeoutTimer = nullptr;
    QTimer *tcpIdleCloseTimer = nullptr;
    QTimer *tcpProfileSyncTimer = nullptr;
    QQueue<PendingTcpIcon> tcpIconQueue;
    bool tcpSendingCurrent = false;
    qint64 tcpBytesRemaining = 0;

    QComboBox *cmbProfiles;
    QPushButton *btnSaveProfile;
    QLabel *lblSerialStatus;
    int currentProfile = 1;

    QLabel *lblSelectedBtn;
    QLineEdit *txtExecPath;
    QLineEdit *txtTitle;
    QLineEdit *txtIconPath;
    QPushButton *btnBrowseIcon;
    QPushButton *btnSave;
    QPushButton *btnClear;

    QComboBox *cmbEnc1;
    QComboBox *cmbEnc2;
    QComboBox *cmbEnc3;
    QComboBox *cmbEnc4;
    QPushButton *btnRefreshAudio;
};

#endif // MAINWINDOW_H
