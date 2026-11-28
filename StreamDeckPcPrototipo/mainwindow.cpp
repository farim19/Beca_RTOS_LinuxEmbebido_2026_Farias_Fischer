#include "mainwindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QFrame>
#include <QFileDialog>
#include <QProcess>
#include <QMessageBox>
#include <QStringList>
#include <QStyle>
#include <QIcon>
#include <QImageReader>
#include <QFile>
#include <QDir>
#include <QSettings>
#include <QTimer>
#include <QTime>
#include <QTextStream>
#include <QFileInfo>
#include <QFileIconProvider>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QUrl>
#include <QBuffer>
#include <QPainter>
#include <QPoint>
#include <QPixmap>
#include <QApplication>
#include <QCoreApplication>
#include <QThread>
#include <queue>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <dwmapi.h>

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void **) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void **) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void *, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR wszDeviceId, ERole eRole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

static const GUID CLSID_PolicyConfigClient_Local = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
static const GUID IID_IPolicyConfig_Local        = {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}};
static const PROPERTYKEY PKEY_Device_FriendlyName_Local = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

static QString simplifyAudioDeviceName(const QString &fullName) {
    if (fullName.contains("Headphone", Qt::CaseInsensitive) || fullName.contains("Auricular", Qt::CaseInsensitive) || fullName.contains("Headset", Qt::CaseInsensitive)) {
        return "Auric.";
    }
    if (fullName.contains("Speaker", Qt::CaseInsensitive) || fullName.contains("Altavoz", Qt::CaseInsensitive) || fullName.contains("Altavoces", Qt::CaseInsensitive) || fullName.contains("Realtek", Qt::CaseInsensitive)) {
        return "Parlante";
    }
    if (fullName.contains("NVIDIA", Qt::CaseInsensitive) || fullName.contains("HDMI", Qt::CaseInsensitive) || fullName.contains("Monitor", Qt::CaseInsensitive) || fullName.contains("Display", Qt::CaseInsensitive)) {
        return "Monitor";
    }
    QString shortName = fullName.section('(', 0, 0).trimmed();
    if (shortName.length() > 9) shortName = shortName.left(9);
    return shortName.isEmpty() ? "Audio" : shortName;
}

static QString getActiveAudioOutputShortName() {
    QString result = "Audio";
    CoInitialize(NULL);
    IMMDeviceEnumerator *pEnum = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, IID_IMMDeviceEnumerator, (void**)&pEnum))) {
        IMMDevice *pDef = nullptr;
        if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &pDef))) {
            IPropertyStore *pProps = nullptr;
            if (SUCCEEDED(pDef->OpenPropertyStore(STGM_READ, &pProps))) {
                PROPVARIANT varName;
                PropVariantInit(&varName);
                if (SUCCEEDED(pProps->GetValue(PKEY_Device_FriendlyName_Local, &varName)) && varName.vt == VT_LPWSTR) {
                    result = simplifyAudioDeviceName(QString::fromWCharArray(varName.pwszVal));
                }
                PropVariantClear(&varName);
                pProps->Release();
            }
            pDef->Release();
        }
        pEnum->Release();
    }
    CoUninitialize();
    return result;
}

static void cycleAudioOutputDevice() {
    CoInitialize(NULL);
    IMMDeviceEnumerator *pEnum = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, IID_IMMDeviceEnumerator, (void**)&pEnum))) {
        QString currentId;
        IMMDevice *pDef = nullptr;
        if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &pDef))) {
            LPWSTR wstrId = nullptr;
            if (SUCCEEDED(pDef->GetId(&wstrId))) {
                currentId = QString::fromWCharArray(wstrId);
                CoTaskMemFree(wstrId);
            }
            pDef->Release();
        }

        IMMDeviceCollection *pCollection = nullptr;
        if (SUCCEEDED(pEnum->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &pCollection))) {
            UINT count = 0;
            pCollection->GetCount(&count);
            if (count > 1) {
                QStringList ids;
                int curIdx = -1;
                for (UINT i = 0; i < count; ++i) {
                    IMMDevice *pDev = nullptr;
                    if (SUCCEEDED(pCollection->Item(i, &pDev))) {
                        LPWSTR devId = nullptr;
                        if (SUCCEEDED(pDev->GetId(&devId))) {
                            QString idStr = QString::fromWCharArray(devId);
                            if (idStr == currentId) curIdx = ids.size();
                            ids.append(idStr);
                            CoTaskMemFree(devId);
                        }
                        pDev->Release();
                    }
                }

                if (!ids.isEmpty()) {
                    int nextIdx = (curIdx + 1) % ids.size();
                    std::wstring nextWStr = ids[nextIdx].toStdWString();
                    IPolicyConfig *pPolicyConfig = nullptr;
                    if (SUCCEEDED(CoCreateInstance(CLSID_PolicyConfigClient_Local, NULL, CLSCTX_ALL, IID_IPolicyConfig_Local, (void**)&pPolicyConfig))) {
                        pPolicyConfig->SetDefaultEndpoint(nextWStr.c_str(), eConsole);
                        pPolicyConfig->SetDefaultEndpoint(nextWStr.c_str(), eMultimedia);
                        pPolicyConfig->SetDefaultEndpoint(nextWStr.c_str(), eCommunications);
                        pPolicyConfig->Release();
                    }
                }
            }
            pCollection->Release();
        }
        pEnum->Release();
    }
    CoUninitialize();
}

static QImage prepareTransparentIcon(const QImage &src, int targetSize) {
    if (src.isNull()) return QImage();

    QImage img = src.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    if (w <= 0 || h <= 0) return QImage();

    bool hasTransparency = false;
    for (int y = 0; y < h && !hasTransparency; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) < 250) {
                hasTransparency = true;
                break;
            }
        }
    }

    if (!hasTransparency && w >= 4 && h >= 4) {
        auto isNearWhite = [](QRgb px) {
            return qRed(px) >= 240 && qGreen(px) >= 240 && qBlue(px) >= 240;
        };
        int whiteCorners = 0;
        if (isNearWhite(img.pixel(0, 0))) ++whiteCorners;
        if (isNearWhite(img.pixel(w - 1, 0))) ++whiteCorners;
        if (isNearWhite(img.pixel(0, h - 1))) ++whiteCorners;
        if (isNearWhite(img.pixel(w - 1, h - 1))) ++whiteCorners;

        if (whiteCorners >= 3) {
            std::vector<unsigned char> visited(static_cast<size_t>(w * h), 0);
            std::queue<QPoint> bfs;

            auto tryPush = [&](int x, int y) {
                if (x < 0 || x >= w || y < 0 || y >= h) return;
                size_t idx = static_cast<size_t>(y * w + x);
                if (visited[idx]) return;
                QRgb px = img.pixel(x, y);
                if (qRed(px) >= 235 && qGreen(px) >= 235 && qBlue(px) >= 235) {
                    visited[idx] = 1;
                    bfs.push(QPoint(x, y));
                }
            };

            for (int x = 0; x < w; ++x) {
                tryPush(x, 0);
                tryPush(x, h - 1);
            }
            for (int y = 0; y < h; ++y) {
                tryPush(0, y);
                tryPush(w - 1, y);
            }

            while (!bfs.empty()) {
                QPoint pt = bfs.front();
                bfs.pop();
                img.setPixel(pt, qRgba(0, 0, 0, 0));

                tryPush(pt.x() + 1, pt.y());
                tryPush(pt.x() - 1, pt.y());
                tryPush(pt.x(), pt.y() + 1);
                tryPush(pt.x(), pt.y() - 1);
            }

            for (int y = 0; y < h; ++y) {
                QRgb *line = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    if (qAlpha(line[x]) == 0) continue;
                    bool adjTransp = (x > 0 && qAlpha(line[x - 1]) == 0) ||
                                     (x + 1 < w && qAlpha(line[x + 1]) == 0) ||
                                     (y > 0 && qAlpha(img.pixel(x, y - 1)) == 0) ||
                                     (y + 1 < h && qAlpha(img.pixel(x, y + 1)) == 0);
                    if (adjTransp) {
                        int r = qRed(line[x]);
                        int g = qGreen(line[x]);
                        int b = qBlue(line[x]);
                        int maxC = qMax(r, qMax(g, b));
                        int minC = qMin(r, qMin(g, b));
                        if (minC >= 200 && (maxC - minC) <= 22) {
                            int alpha = qBound(0, (255 - minC) * 4, 255);
                            line[x] = qRgba(r, g, b, alpha);
                        }
                    }
                }
            }
        }
    }

    QImage scaled = (w == targetSize && h == targetSize)
                        ? img
                        : img.scaled(targetSize, targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QImage canvas(targetSize, targetSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.drawImage((targetSize - scaled.width()) / 2,
                      (targetSize - scaled.height()) / 2,
                      scaled);
    painter.end();
    return canvas;
}

#ifdef Q_OS_WIN
static QImage hbitmapToArgbImage(HBITMAP hBmp) {
    if (!hBmp) return QImage();

    BITMAP bm = {};
    if (GetObjectW(hBmp, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return QImage();
    }

    const int w = bm.bmWidth;
    const int h = bm.bmHeight;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    HDC hdc = GetDC(NULL);
    int res = GetDIBits(hdc, hBmp, 0, static_cast<UINT>(h), img.bits(), &bmi, DIB_RGB_COLORS);
    ReleaseDC(NULL, hdc);

    if (res == 0) {
        return QImage();
    }

    bool hasAlpha = false;
    bool hasColor = false;
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) != 0) hasAlpha = true;
            if ((line[x] & 0x00FFFFFF) != 0) hasColor = true;
        }
    }

    if (!hasAlpha && hasColor) {
        return QImage();
    }

    return img.convertToFormat(QImage::Format_ARGB32);
}

static QImage hiconToArgbImage(HICON hIcon) {
    if (!hIcon) return QImage();

    ICONINFO ii = {};
    if (!GetIconInfo(hIcon, &ii)) {
        return QImage();
    }

    QImage result;
    if (ii.hbmColor) {
        BITMAP bm = {};
        if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) != 0 && bm.bmWidth > 0 && bm.bmHeight > 0) {
            const int w = bm.bmWidth;
            const int h = bm.bmHeight;

            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            QImage colorImg(w, h, QImage::Format_ARGB32);
            colorImg.fill(Qt::transparent);

            HDC hdc = GetDC(NULL);
            int resColor = GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(h), colorImg.bits(), &bmi, DIB_RGB_COLORS);

            bool hasAlpha = false;
            if (resColor != 0) {
                for (int y = 0; y < h && !hasAlpha; ++y) {
                    const QRgb *line = reinterpret_cast<const QRgb*>(colorImg.constScanLine(y));
                    for (int x = 0; x < w; ++x) {
                        if (qAlpha(line[x]) != 0) {
                            hasAlpha = true;
                            break;
                        }
                    }
                }

                if (!hasAlpha && ii.hbmMask) {
                    QImage maskImg(w, h, QImage::Format_ARGB32);
                    int resMask = GetDIBits(hdc, ii.hbmMask, 0, static_cast<UINT>(h), maskImg.bits(), &bmi, DIB_RGB_COLORS);
                    if (resMask != 0) {
                        for (int y = 0; y < h; ++y) {
                            QRgb *cLine = reinterpret_cast<QRgb*>(colorImg.scanLine(y));
                            const QRgb *mLine = reinterpret_cast<const QRgb*>(maskImg.constScanLine(y));
                            for (int x = 0; x < w; ++x) {
                                if (qRed(mLine[x]) == 0) {
                                    cLine[x] = qRgba(qRed(cLine[x]), qGreen(cLine[x]), qBlue(cLine[x]), 255);
                                } else {
                                    cLine[x] = qRgba(0, 0, 0, 0);
                                }
                            }
                        }
                    }
                }
                result = colorImg;
            }
            ReleaseDC(NULL, hdc);
        }
    }

    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return result;
}

static QImage extractShellIconImage(const QString &filePath, int targetSize) {
    if (filePath.isEmpty()) return QImage();

    QString nativePath = QDir::toNativeSeparators(filePath);
    std::wstring wPath = nativePath.toStdWString();

    QImage img;
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    bool shouldUninit = (hrCo == S_OK || hrCo == S_FALSE);

    IShellItemImageFactory *pFactory = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(wPath.c_str(), nullptr, IID_PPV_ARGS(&pFactory))) && pFactory) {
        HBITMAP hBmp = nullptr;
        SIZE sz = { 128, 128 };
        if (SUCCEEDED(pFactory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hBmp)) && hBmp) {
            img = hbitmapToArgbImage(hBmp);
            DeleteObject(hBmp);
        }
        pFactory->Release();
    }

    if (img.isNull()) {
        SHFILEINFOW sfi = {};
        if (SHGetFileInfoW(wPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) != 0 && sfi.hIcon) {
            img = hiconToArgbImage(sfi.hIcon);
            DestroyIcon(sfi.hIcon);
        }
    }

    if (shouldUninit) {
        CoUninitialize();
    }

    if (img.isNull()) {
        QFileIconProvider provider;
        QIcon ico = provider.icon(QFileInfo(filePath));
        if (!ico.isNull()) {
            img = ico.pixmap(128, 128).toImage();
        }
    }

    return prepareTransparentIcon(img, targetSize);
}
#endif

struct WindowFinderData {
    QString targetExeName;
    QString targetTitle;
    QString targetBaseName;
    DWORD selfPid;
    HWND bestMatch;
    HWND partialMatch;
    HWND titleFallbackMatch;
};

static QString getProcessExeNameLimited(DWORD pid) {
    if (pid == 0) return QString();
    QString exeName;
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProcess) {
        WCHAR fullPathW[MAX_PATH * 2] = {0};
        DWORD size = MAX_PATH * 2;
        if (QueryFullProcessImageNameW(hProcess, 0, fullPathW, &size)) {
            QString fullPath = QString::fromWCharArray(fullPathW, static_cast<int>(size));
            exeName = QFileInfo(fullPath).fileName().toLower();
        }
        CloseHandle(hProcess);
    }
    return exeName;
}

static BOOL CALLBACK FindWindowProc(HWND hwnd, LPARAM lParam) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != (HWND)0) return TRUE;
    if ((GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) return TRUE;

    BOOL cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
        if (cloaked != 0 && !IsIconic(hwnd)) return TRUE;
    }

    WindowFinderData* data = reinterpret_cast<WindowFinderData*>(lParam);
    WCHAR titleW[MAX_PATH] = {0};
    GetWindowTextW(hwnd, titleW, MAX_PATH);
    QString winTitle = QString::fromWCharArray(titleW).trimmed();
    if (winTitle.isEmpty()) return TRUE;
    if (winTitle == "Default IME" || winTitle == "MSCTFIME UI" ||
        winTitle == "Program Manager" || winTitle == "Configurador Stream Deck") {
        return TRUE;
    }

    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId == data->selfPid) return TRUE;

    QString currentExe = getProcessExeNameLimited(processId);
    QString targetExe = data->targetExeName.toLower();

    bool titleMatches = (!data->targetTitle.isEmpty() && winTitle.contains(data->targetTitle, Qt::CaseInsensitive)) ||
                        (!data->targetBaseName.isEmpty() && winTitle.contains(data->targetBaseName, Qt::CaseInsensitive));
    bool exeMatches = !targetExe.isEmpty() && targetExe.endsWith(".exe") && (currentExe == targetExe);
    bool isBrowser = (currentExe == "chrome.exe" || currentExe == "msedge.exe" || currentExe == "brave.exe");
    bool isUwpHost = (currentExe == "applicationframehost.exe" ||
                      currentExe == "whatsapp.exe" ||
                      currentExe == "whatsapp.root.exe");
    bool isWhatsAppTarget = data->targetTitle.contains("whatsapp", Qt::CaseInsensitive) ||
                            data->targetBaseName.contains("whatsapp", Qt::CaseInsensitive) ||
                            data->targetExeName.contains("whatsapp", Qt::CaseInsensitive);
    bool isWhatsAppProc = (currentExe == "whatsapp.exe" || currentExe == "whatsapp.root.exe");

    if ((exeMatches && titleMatches) ||
        (isBrowser && titleMatches) ||
        (isUwpHost && titleMatches) ||
        (isWhatsAppTarget && isWhatsAppProc)) {
        data->bestMatch = hwnd;
        return FALSE;
    }
    if (exeMatches) {
        if (!data->partialMatch) data->partialMatch = hwnd;
    } else if (titleMatches) {
        if (!data->titleFallbackMatch) data->titleFallbackMatch = hwnd;
    }
    return TRUE;
}

static void openOrFocusApp(const QString& execPath, const QString& buttonTitle) {
    if (execPath.isEmpty()) return;
    QString actualExe = execPath;
    if (actualExe.endsWith(".lnk", Qt::CaseInsensitive)) {
        QString target = QFileInfo(execPath).symLinkTarget();
        if (!target.isEmpty()) actualExe = target;
    }

    WindowFinderData data;
    data.targetExeName = QFileInfo(actualExe).fileName();
    data.targetTitle = buttonTitle;
    data.targetBaseName = QFileInfo(execPath).completeBaseName();
    data.selfPid = GetCurrentProcessId();
    data.bestMatch = nullptr;
    data.partialMatch = nullptr;
    data.titleFallbackMatch = nullptr;

    EnumWindows(FindWindowProc, reinterpret_cast<LPARAM>(&data));
    HWND targetHwnd = data.bestMatch
                          ? data.bestMatch
                          : (data.partialMatch ? data.partialMatch : data.titleFallbackMatch);

    if (targetHwnd != nullptr) {
        HWND fgHwnd = GetForegroundWindow();
        WCHAR fgTitleW[MAX_PATH] = {0};
        if (fgHwnd) GetWindowTextW(fgHwnd, fgTitleW, MAX_PATH);
        QString currentFgTitle = QString::fromWCharArray(fgTitleW);

        bool isFg = (fgHwnd == targetHwnd) ||
                    (fgHwnd != nullptr && (GetAncestor(fgHwnd, GA_ROOT) == targetHwnd ||
                                           GetAncestor(fgHwnd, GA_ROOTOWNER) == targetHwnd));

        if (IsIconic(targetHwnd)) {
            ShowWindow(targetHwnd, SW_RESTORE);
            DWORD dwMyID = GetCurrentThreadId();
            DWORD dwCurID = fgHwnd ? GetWindowThreadProcessId(fgHwnd, NULL) : 0;
            if (dwCurID != 0 && dwCurID != dwMyID) AttachThreadInput(dwMyID, dwCurID, TRUE);
            SetForegroundWindow(targetHwnd);
            if (dwCurID != 0 && dwCurID != dwMyID) AttachThreadInput(dwMyID, dwCurID, FALSE);
        } else if (isFg || currentFgTitle.contains("Simulador", Qt::CaseInsensitive)) {
            ShowWindow(targetHwnd, SW_MINIMIZE);
            if (!IsIconic(targetHwnd)) {
                PostMessageW(targetHwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            }
        } else {
            ShowWindow(targetHwnd, SW_SHOW);
            DWORD dwMyID = GetCurrentThreadId();
            DWORD dwCurID = fgHwnd ? GetWindowThreadProcessId(fgHwnd, NULL) : 0;
            if (dwCurID != 0 && dwCurID != dwMyID) AttachThreadInput(dwMyID, dwCurID, TRUE);
            SetWindowPos(targetHwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
            SetWindowPos(targetHwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
            SetForegroundWindow(targetHwnd);
            if (dwCurID != 0 && dwCurID != dwMyID) AttachThreadInput(dwMyID, dwCurID, FALSE);
            SetFocus(targetHwnd);
            SetActiveWindow(targetHwnd);
        }
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(execPath));
    }
}

struct AudioApp { QString exeName; QString displayName; QIcon icon; };

static QList<AudioApp> getActiveAudioApps() {
    QList<AudioApp> activeApps; CoInitialize(NULL); IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultDevice = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice))) {
            IAudioSessionManager2 *sessionManager = nullptr;
            if (SUCCEEDED(defaultDevice->Activate(IID_IAudioSessionManager2, CLSCTX_ALL, NULL, (void**)&sessionManager))) {
                IAudioSessionEnumerator *sessionEnumerator = nullptr;
                if (SUCCEEDED(sessionManager->GetSessionEnumerator(&sessionEnumerator))) {
                    int sessionCount; sessionEnumerator->GetCount(&sessionCount);
                    for (int i = 0; i < sessionCount; i++) {
                        IAudioSessionControl *sessionControl = nullptr; sessionEnumerator->GetSession(i, &sessionControl);
                        if (sessionControl) {
                            IAudioSessionControl2 *sessionControl2 = nullptr; sessionControl->QueryInterface(IID_IAudioSessionControl2, (void**)&sessionControl2);
                            if (sessionControl2) {
                                DWORD processId = 0; sessionControl2->GetProcessId(&processId);
                                if (processId != 0) {
                                    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, processId);
                                    if (hProcess) {
                                        WCHAR exeNameW[MAX_PATH]; WCHAR fullPathW[MAX_PATH];
                                        if (GetModuleBaseNameW(hProcess, NULL, exeNameW, MAX_PATH) && GetModuleFileNameExW(hProcess, NULL, fullPathW, MAX_PATH)) {
                                            QString exeName = QString::fromWCharArray(exeNameW); QString fullPath = QString::fromWCharArray(fullPathW); bool exists = false;
                                            for (const auto& app : activeApps) { if (app.exeName.compare(exeName, Qt::CaseInsensitive) == 0) { exists = true; break; } }
                                            if (!exists) {
                                                AudioApp app;
                                                app.exeName = exeName;
                                                QImage shellImg = extractShellIconImage(fullPath, 48);
                                                if (!shellImg.isNull()) {
                                                    app.icon = QIcon(QPixmap::fromImage(shellImg));
                                                } else {
                                                    QFileIconProvider provider;
                                                    app.icon = provider.icon(QFileInfo(fullPath));
                                                }
                                                app.displayName = QFileInfo(fullPath).baseName();
                                                if (!app.displayName.isEmpty()) app.displayName[0] = app.displayName[0].toUpper();

                                                if (exeName.compare("msedge.exe", Qt::CaseInsensitive) == 0) { app.displayName = "Microsoft Edge"; }
                                                else if (exeName.compare("brave.exe", Qt::CaseInsensitive) == 0) {
                                                    app.displayName = "YouTube Music";
                                                    QString appPath = QCoreApplication::applicationDirPath();
                                                    QString ytPath = QFile::exists(appPath + "/icons/ytmusic.png")
                                                                         ? (appPath + "/icons/ytmusic.png")
                                                                         : (appPath + "/ytmusic.png");
                                                    app.icon = QIcon(ytPath);
                                                }
                                                else if (exeName.compare("lghub_agent.exe", Qt::CaseInsensitive) == 0) { app.displayName = "Logitech G HUB"; }
                                                else if (exeName.compare("wallpaper32.exe", Qt::CaseInsensitive) == 0) { app.displayName = "Wallpaper Engine"; }
                                                activeApps.append(app);
                                            }
                                        }
                                        CloseHandle(hProcess);
                                    }
                                }
                                sessionControl2->Release();
                            }
                            sessionControl->Release();
                        }
                    }
                    sessionEnumerator->Release();
                }
                sessionManager->Release();
            }
            defaultDevice->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize(); return activeApps;
}

static void changeAppVolume(const QString& targetExe, int diff) {
    if (diff == 0) return; CoInitialize(NULL); IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultDevice = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice))) {
            IAudioSessionManager2 *sessionManager = nullptr;
            if (SUCCEEDED(defaultDevice->Activate(IID_IAudioSessionManager2, CLSCTX_ALL, NULL, (void**)&sessionManager))) {
                IAudioSessionEnumerator *sessionEnumerator = nullptr;
                if (SUCCEEDED(sessionManager->GetSessionEnumerator(&sessionEnumerator))) {
                    int sessionCount; sessionEnumerator->GetCount(&sessionCount);
                    for (int i = 0; i < sessionCount; i++) {
                        IAudioSessionControl *sessionControl = nullptr; sessionEnumerator->GetSession(i, &sessionControl);
                        if (sessionControl) {
                            IAudioSessionControl2 *sessionControl2 = nullptr; sessionControl->QueryInterface(IID_IAudioSessionControl2, (void**)&sessionControl2);
                            if (sessionControl2) {
                                DWORD processId = 0; sessionControl2->GetProcessId(&processId);
                                if (processId != 0) {
                                    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, processId);
                                    if (hProcess) {
                                        WCHAR processName[MAX_PATH];
                                        if (GetModuleBaseNameW(hProcess, NULL, processName, MAX_PATH)) {
                                            QString exeName = QString::fromWCharArray(processName);
                                            if (exeName.compare(targetExe, Qt::CaseInsensitive) == 0) {
                                                ISimpleAudioVolume *simpleVolume = nullptr; sessionControl->QueryInterface(IID_ISimpleAudioVolume, (void**)&simpleVolume);
                                                if (simpleVolume) { float currentVol; simpleVolume->GetMasterVolume(&currentVol); float newVol = currentVol + (0.02f * diff); if (newVol > 1.0f) newVol = 1.0f; if (newVol < 0.0f) newVol = 0.0f; simpleVolume->SetMasterVolume(newVol, NULL); simpleVolume->Release(); }
                                            }
                                        }
                                        CloseHandle(hProcess);
                                    }
                                }
                                sessionControl2->Release();
                            }
                            sessionControl->Release();
                        }
                    }
                    sessionEnumerator->Release();
                }
                sessionManager->Release();
            }
            defaultDevice->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize();
}

static void toggleAppMute(const QString& targetExe) {
    CoInitialize(NULL); IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultDevice = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice))) {
            IAudioSessionManager2 *sessionManager = nullptr;
            if (SUCCEEDED(defaultDevice->Activate(IID_IAudioSessionManager2, CLSCTX_ALL, NULL, (void**)&sessionManager))) {
                IAudioSessionEnumerator *sessionEnumerator = nullptr;
                if (SUCCEEDED(sessionManager->GetSessionEnumerator(&sessionEnumerator))) {
                    int sessionCount; sessionEnumerator->GetCount(&sessionCount);
                    for (int i = 0; i < sessionCount; i++) {
                        IAudioSessionControl *sessionControl = nullptr; sessionEnumerator->GetSession(i, &sessionControl);
                        if (sessionControl) {
                            IAudioSessionControl2 *sessionControl2 = nullptr; sessionControl->QueryInterface(IID_IAudioSessionControl2, (void**)&sessionControl2);
                            if (sessionControl2) {
                                DWORD processId = 0; sessionControl2->GetProcessId(&processId);
                                if (processId != 0) {
                                    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, processId);
                                    if (hProcess) {
                                        WCHAR processName[MAX_PATH];
                                        if (GetModuleBaseNameW(hProcess, NULL, processName, MAX_PATH)) {
                                            QString exeName = QString::fromWCharArray(processName);
                                            if (exeName.compare(targetExe, Qt::CaseInsensitive) == 0) {
                                                ISimpleAudioVolume *simpleVolume = nullptr; sessionControl->QueryInterface(IID_ISimpleAudioVolume, (void**)&simpleVolume);
                                                if (simpleVolume) { BOOL isMuted; simpleVolume->GetMute(&isMuted); simpleVolume->SetMute(!isMuted, NULL); simpleVolume->Release(); }
                                            }
                                        }
                                        CloseHandle(hProcess);
                                    }
                                }
                                sessionControl2->Release();
                            }
                            sessionControl->Release();
                        }
                    }
                    sessionEnumerator->Release();
                }
                sessionManager->Release();
            }
            defaultDevice->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize();
}

static void toggleMicrophoneMute() {
    CoInitialize(NULL); IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultMic = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &defaultMic))) {
            IAudioEndpointVolume *endpointVolume = nullptr;
            if (SUCCEEDED(defaultMic->Activate(IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void**)&endpointVolume))) {
                BOOL isMuted = FALSE; endpointVolume->GetMute(&isMuted); endpointVolume->SetMute(!isMuted, NULL); endpointVolume->Release();
            }
            defaultMic->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize();
}

static void changeMicrophoneVolume(int diff) {
    if (diff == 0) return; CoInitialize(NULL); IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultMic = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &defaultMic))) {
            IAudioEndpointVolume *endpointVolume = nullptr;
            if (SUCCEEDED(defaultMic->Activate(IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void**)&endpointVolume))) {
                float currentVol = 0.0f; endpointVolume->GetMasterVolumeLevelScalar(&currentVol); float newVol = currentVol + (0.02f * diff); if (newVol > 1.0f) newVol = 1.0f; if (newVol < 0.0f) newVol = 0.0f; endpointVolume->SetMasterVolumeLevelScalar(newVol, NULL); endpointVolume->Release();
            }
            defaultMic->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize();
}

static void getMicrophoneState(int &outPercent, bool &outMuted) {
    outPercent = 50;
    outMuted = false;
    CoInitialize(NULL);
    IMMDeviceEnumerator *deviceEnumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, IID_IMMDeviceEnumerator, (LPVOID *)&deviceEnumerator))) {
        IMMDevice *defaultMic = nullptr;
        if (SUCCEEDED(deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &defaultMic))) {
            IAudioEndpointVolume *endpointVolume = nullptr;
            if (SUCCEEDED(defaultMic->Activate(IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void**)&endpointVolume))) {
                float scalar = 0.5f;
                BOOL muted = FALSE;
                endpointVolume->GetMasterVolumeLevelScalar(&scalar);
                endpointVolume->GetMute(&muted);
                outPercent = static_cast<int>(scalar * 100.0f + 0.5f);
                outMuted = (muted != FALSE);
                endpointVolume->Release();
            }
            defaultMic->Release();
        }
        deviceEnumerator->Release();
    }
    CoUninitialize();
}

static int getCpuUsagePercent() {
    static ULARGE_INTEGER prevIdle = {0}, prevKernel = {0}, prevUser = {0};
    FILETIME ftIdle, ftKernel, ftUser;
    if (!GetSystemTimes(&ftIdle, &ftKernel, &ftUser)) return 0;

    ULARGE_INTEGER idle, kernel, user;
    idle.LowPart = ftIdle.dwLowDateTime;     idle.HighPart = ftIdle.dwHighDateTime;
    kernel.LowPart = ftKernel.dwLowDateTime; kernel.HighPart = ftKernel.dwHighDateTime;
    user.LowPart = ftUser.dwLowDateTime;     user.HighPart = ftUser.dwHighDateTime;

    ULONGLONG dIdle = idle.QuadPart - prevIdle.QuadPart;
    ULONGLONG dKernel = kernel.QuadPart - prevKernel.QuadPart;
    ULONGLONG dUser = user.QuadPart - prevUser.QuadPart;

    prevIdle = idle; prevKernel = kernel; prevUser = user;

    ULONGLONG total = dKernel + dUser;
    if (total == 0) return 0;
    int cpu = static_cast<int>(((total - dIdle) * 100ULL) / total);
    return qBound(0, cpu, 100);
}

static int getRamUsagePercent() {
    MEMORYSTATUSEX mem;
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        return static_cast<int>(mem.dwMemoryLoad);
    }
    return 0;
}
#endif

static QImage loadRawImageFile(const QString &filePath) {
    if (filePath.isEmpty()) return QImage();
    QImageReader reader(filePath);
    reader.setDecideFormatFromContent(true);
    QImage img = reader.read();
    if (!img.isNull()) return img;
    QIcon ico(filePath);
    if (!ico.isNull()) {
        return ico.pixmap(128, 128).toImage();
    }
    return QImage();
}

DeckButton::DeckButton(int id, QWidget *parent) : QToolButton(parent), id(id) {
    setFixedSize(90, 90);
    setText(QString("Botón %1").arg(id));
    setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    setIconSize(QSize(40, 40));
    setAcceptDrops(true);
}

void DeckButton::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void DeckButton::dropEvent(QDropEvent *event) {
    const QMimeData *mimeData = event->mimeData();
    if (mimeData->hasUrls()) {
        QString filePath = mimeData->urls().at(0).toLocalFile();
        if (filePath.endsWith(".exe", Qt::CaseInsensitive) || filePath.endsWith(".lnk", Qt::CaseInsensitive)) {
            emit fileDropped(id, filePath);
            event->acceptProposedAction();
        }
    }
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), currentSelectedButton(nullptr), serialPort(nullptr) {
    setupUI();
    applyStyles();
    initIconTcpClient();
    setMinimumSize(950, 620);
    setWindowTitle("Configurador Stream Deck");

    loadProfile(1, false);
    initSerialPort();
    if ((!serialPort || !serialPort->isOpen()) && tcpProfileSyncTimer) {
        tcpProfileSyncTimer->start(100);
    }

    telemetryTimer = new QTimer(this);
    connect(telemetryTimer, &QTimer::timeout, this, &MainWindow::sendSystemTelemetry);
    telemetryTimer->start(2000);
}

MainWindow::~MainWindow() {
    if (tcpProfileSyncTimer) tcpProfileSyncTimer->stop();
    if (tcpConnectTimeoutTimer) tcpConnectTimeoutTimer->stop();
    if (tcpIdleCloseTimer) tcpIdleCloseTimer->stop();
    if (iconTcpSocket) iconTcpSocket->abort();
    if (serialPort && serialPort->isOpen()) serialPort->close();
}

void MainWindow::sendSystemTelemetry() {
    if (!serialPort || !serialPort->isOpen()) return;
#ifdef Q_OS_WIN
    QString timeStr = QTime::currentTime().toString("HH:mm");
    int micVol = 50;
    bool micMuted = false;
    getMicrophoneState(micVol, micMuted);
    int cpu = getCpuUsagePercent();
    int ram = getRamUsagePercent();
    QString audioOut = getActiveAudioOutputShortName();

    QString packet = QString("SYS||%1||%2||%3||%4||%5||%6\n")
                         .arg(timeStr)
                         .arg(micVol)
                         .arg(micMuted ? 1 : 0)
                         .arg(cpu)
                         .arg(ram)
                         .arg(audioOut);
    serialPort->write(packet.toUtf8());
    serialPort->flush();
#endif
}

void MainWindow::setupUI() {
    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);
    QHBoxLayout *mainLayout = new QHBoxLayout(centralWidget);
    mainLayout->setContentsMargins(30, 30, 30, 30); mainLayout->setSpacing(30);

    QWidget *gridContainer = new QWidget();
    QGridLayout *gridLayout = new QGridLayout(gridContainer);
    gridLayout->setSpacing(20);

    int btnId = 1;
    for(int row = 0; row < 3; ++row) {
        for(int col = 0; col < 5; ++col) {
            DeckButton *btn = new DeckButton(btnId, this);
            deckButtons.append(btn);
            gridLayout->addWidget(btn, row, col);
            connect(btn, &QToolButton::clicked, [this, btnId]() { onDeckButtonClicked(btnId); });

            connect(btn, &DeckButton::fileDropped, this, [this](int id, const QString &filePath) {
                onDeckButtonClicked(id);
                txtExecPath->setText(filePath);
                txtTitle->setText(QFileInfo(filePath).completeBaseName());
                txtIconPath->setText(filePath);
                onSaveConfig();
            });
            btnId++;
        }
    }
    mainLayout->addWidget(gridContainer, 2);

    QWidget *rightPanel = new QWidget();
    rightPanel->setFixedWidth(360);
    QVBoxLayout *rightPanelLayout = new QVBoxLayout(rightPanel);
    rightPanelLayout->setContentsMargins(0, 0, 0, 0);
    rightPanelLayout->setSpacing(10);

    lblSerialStatus = new QLabel("USB: Buscando COM4...");
    lblSerialStatus->setStyleSheet("color: #ff9800; font-weight: bold; font-size: 12px;");
    rightPanelLayout->addWidget(lblSerialStatus);

    QFrame *profileBar = new QFrame();
    profileBar->setObjectName("ProfileBar");
    QHBoxLayout *profileLayout = new QHBoxLayout(profileBar);
    profileLayout->setContentsMargins(10, 8, 10, 8);
    profileLayout->setSpacing(8);

    QLabel *lblProfile = new QLabel("Perfil:");
    lblProfile->setStyleSheet("color: #00b4d8; font-weight: bold; font-size: 13px;");

    cmbProfiles = new QComboBox();
    cmbProfiles->addItem("Perfil 1 (Principal)", 1);
    cmbProfiles->addItem("Perfil 2", 2);
    cmbProfiles->addItem("Perfil 3", 3);

    btnSaveProfile = new QPushButton("Guardar Perfil");
    btnSaveProfile->setObjectName("btnSaveProfile");
    btnSaveProfile->setMinimumHeight(30);
    btnSaveProfile->setFixedWidth(115);

    profileLayout->addWidget(lblProfile);
    profileLayout->addWidget(cmbProfiles, 1);
    profileLayout->addWidget(btnSaveProfile);
    rightPanelLayout->addWidget(profileBar);

    QTabWidget *tabWidget = new QTabWidget();

    QWidget *tabBotones = new QWidget();
    QVBoxLayout *inspectorLayout = new QVBoxLayout(tabBotones);
    lblSelectedBtn = new QLabel("Seleccioná un botón...");
    lblSelectedBtn->setStyleSheet("color: #00b4d8; font-weight: bold; font-size: 14px;");

    QLabel *lblPath = new QLabel("1. Ruta de la Aplicación (Solo Arrastrar):");
    txtExecPath = new QLineEdit();
    txtExecPath->setReadOnly(true);
    txtExecPath->setPlaceholderText("Arrastrá un archivo al botón de la grilla...");

    QLabel *lblTitleField = new QLabel("2. Título (Editable):");
    txtTitle = new QLineEdit();

    QLabel *lblIcon = new QLabel("3. Cambiar Ícono Manualmente:");
    QHBoxLayout *iconLayout = new QHBoxLayout();
    txtIconPath = new QLineEdit();
    btnBrowseIcon = new QPushButton("..."); btnBrowseIcon->setFixedWidth(40);
    iconLayout->addWidget(txtIconPath); iconLayout->addWidget(btnBrowseIcon);

    QHBoxLayout *actionButtonsLayout = new QHBoxLayout();
    btnSave = new QPushButton("Guardar Cambios");
    btnSave->setMinimumHeight(45);
    btnSave->setObjectName("btnSave");

    btnClear = new QPushButton("Eliminar Botón");
    btnClear->setMinimumHeight(45);
    btnClear->setObjectName("btnClear");

    actionButtonsLayout->addWidget(btnSave);
    actionButtonsLayout->addWidget(btnClear);

    inspectorLayout->addWidget(lblSelectedBtn); inspectorLayout->addSpacing(12);
    inspectorLayout->addWidget(lblPath); inspectorLayout->addWidget(txtExecPath); inspectorLayout->addSpacing(8);
    inspectorLayout->addWidget(lblTitleField); inspectorLayout->addWidget(txtTitle); inspectorLayout->addSpacing(8);
    inspectorLayout->addWidget(lblIcon); inspectorLayout->addLayout(iconLayout); inspectorLayout->addSpacing(16);
    inspectorLayout->addLayout(actionButtonsLayout);
    inspectorLayout->addStretch();
    tabWidget->addTab(tabBotones, "Teclas LCD");

    QWidget *tabEncoders = new QWidget();
    QVBoxLayout *encMainLayout = new QVBoxLayout(tabEncoders);
    encMainLayout->setContentsMargins(15, 25, 15, 15);
    QFormLayout *encodersLayout = new QFormLayout(); encodersLayout->setSpacing(20);

    cmbEnc1 = new QComboBox(); cmbEnc1->setIconSize(QSize(20, 20));
    cmbEnc2 = new QComboBox(); cmbEnc2->setIconSize(QSize(20, 20));
    cmbEnc3 = new QComboBox(); cmbEnc3->setIconSize(QSize(20, 20));
    cmbEnc4 = new QComboBox(); cmbEnc4->setIconSize(QSize(20, 20));

    encodersLayout->addRow("Encoder 1:", cmbEnc1); encodersLayout->addRow("Encoder 2:", cmbEnc2);
    encodersLayout->addRow("Encoder 3:", cmbEnc3); encodersLayout->addRow("Encoder 4:", cmbEnc4);

    encMainLayout->addLayout(encodersLayout); encMainLayout->addSpacing(20);
    btnRefreshAudio = new QPushButton("Actualizar Apps de Audio"); btnRefreshAudio->setMinimumHeight(35);
    connect(btnRefreshAudio, &QPushButton::clicked, this, &MainWindow::refreshAudioApps);
    encMainLayout->addWidget(btnRefreshAudio); encMainLayout->addStretch();
    tabWidget->addTab(tabEncoders, "Perillas (Encoders)");

    rightPanelLayout->addWidget(tabWidget, 1);
    mainLayout->addWidget(rightPanel, 1);

    refreshAudioApps();

    connect(cmbProfiles, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onProfileChanged);
    connect(btnSaveProfile, &QPushButton::clicked, this, &MainWindow::onSaveProfileClicked);

    connect(btnBrowseIcon, &QPushButton::clicked, this, &MainWindow::onBrowseIconPath);
    connect(btnSave, &QPushButton::clicked, this, &MainWindow::onSaveConfig);
    connect(btnClear, &QPushButton::clicked, this, &MainWindow::onClearConfig);

    connect(cmbEnc1, QOverload<int>::of(&QComboBox::currentIndexChanged), [this](int){ sendEncoderIcon(1, cmbEnc1); });
    connect(cmbEnc2, QOverload<int>::of(&QComboBox::currentIndexChanged), [this](int){ sendEncoderIcon(2, cmbEnc2); });
    connect(cmbEnc3, QOverload<int>::of(&QComboBox::currentIndexChanged), [this](int){ sendEncoderIcon(3, cmbEnc3); });
    connect(cmbEnc4, QOverload<int>::of(&QComboBox::currentIndexChanged), [this](int){ sendEncoderIcon(4, cmbEnc4); });
}

QIcon MainWindow::loadIconSafe(const QString &filePath) const {
    QImageReader reader(filePath);
    reader.setDecideFormatFromContent(true);
    QImage img = reader.read();
    if (img.isNull()) return QIcon();
    return QIcon(QPixmap::fromImage(img));
}

QString MainWindow::findDebugIcon(const QString &rawName) const {
    QString clean;
    for (QChar c : rawName.toLower()) {
        if (c.isLetterOrNumber()) clean.append(c);
    }
    if (clean == "visualstudiocode") clean = "vscode";
    else if (clean == "youtubemusic") clean = "ytmusic";
    else if (clean == "youtube") clean = "yt";
    else if (clean == "msedge" || clean == "microsoftedge") clean = "edge";
    else if (clean == "volgeneral") clean = "vol";
    else if (clean == "volmic") clean = "mic";

    if (clean.isEmpty()) return QString();

    QString appDir = QCoreApplication::applicationDirPath();
    QString iconsDir = appDir + "/icons";
    QString exactIcons = iconsDir + "/" + clean + ".png";
    if (QFile::exists(exactIcons)) return exactIcons;
    QString exactRoot = appDir + "/" + clean + ".png";
    if (QFile::exists(exactRoot)) return exactRoot;

    QDir dir(iconsDir);
    const QFileInfoList list = dir.entryInfoList(QStringList() << "*.png" << "*.jpg" << "*.webp", QDir::Files);
    for (const QFileInfo &fi : list) {
        QString base;
        for (QChar c : fi.completeBaseName().toLower()) {
            if (c.isLetterOrNumber()) base.append(c);
        }
        if (base.length() >= 3 && (clean.contains(base) || base.contains(clean))) {
            return fi.absoluteFilePath();
        }
    }
    return QString();
}

void MainWindow::onProfileChanged(int index) {
    int profileNum = cmbProfiles->itemData(index).toInt();
    if (profileNum < 1 || profileNum > 3) profileNum = 1;
    loadProfile(profileNum, true);
}

void MainWindow::onSaveProfileClicked() {
    QString iniPath = QCoreApplication::applicationDirPath() + "/profiles.ini";
    QSettings settings(iniPath, QSettings::IniFormat);

    settings.beginGroup(QString("Profile_%1").arg(currentProfile));

    for (int i = 0; i < deckButtons.size(); ++i) {
        DeckButton *btn = deckButtons[i];
        settings.setValue(QString("btn_%1_title").arg(btn->id), btn->text());
        settings.setValue(QString("btn_%1_exec").arg(btn->id), btn->execPath);
        settings.setValue(QString("btn_%1_icon").arg(btn->id), btn->iconPath);
    }

    QComboBox* encCombos[4] = {cmbEnc1, cmbEnc2, cmbEnc3, cmbEnc4};
    for (int i = 0; i < 4; ++i) {
        settings.setValue(QString("enc_%1_data").arg(i + 1), encCombos[i]->currentData().toString());
        settings.setValue(QString("enc_%1_label").arg(i + 1), encCombos[i]->currentText());
    }

    settings.endGroup();
    settings.sync();

    syncCurrentProfileToDevice();

    btnSaveProfile->setText("¡Guardado!");
    QTimer::singleShot(1400, this, [this]() {
        btnSaveProfile->setText("Guardar Perfil");
    });
}

void MainWindow::loadProfile(int profileNum, bool syncToDevice) {
    currentProfile = profileNum;
    QString iniPath = QCoreApplication::applicationDirPath() + "/profiles.ini";
    QSettings settings(iniPath, QSettings::IniFormat);

    settings.beginGroup(QString("Profile_%1").arg(profileNum));

    for (int i = 0; i < deckButtons.size(); ++i) {
        DeckButton *btn = deckButtons[i];
        QString defTitle = QString("Botón %1").arg(btn->id);
        QString title = settings.value(QString("btn_%1_title").arg(btn->id), defTitle).toString();
        QString execPath = settings.value(QString("btn_%1_exec").arg(btn->id), "").toString();
        QString iconPath = settings.value(QString("btn_%1_icon").arg(btn->id), "").toString();

        btn->execPath = execPath;
        btn->iconPath = iconPath;
        btn->setText(title);

        if (!iconPath.isEmpty()) {
            bool isExeOrLnk = iconPath.endsWith(".exe", Qt::CaseInsensitive) ||
                              iconPath.endsWith(".lnk", Qt::CaseInsensitive);
            QString debugPng = findDebugIcon(title);
            if (!isExeOrLnk && QFile::exists(iconPath)) {
                btn->setIcon(loadIconSafe(iconPath));
            } else if (!debugPng.isEmpty()) {
                btn->setIcon(loadIconSafe(debugPng));
            } else if (iconPath.contains("YouTube Music", Qt::CaseInsensitive) || title.contains("YouTube Music", Qt::CaseInsensitive)) {
                QString ytIcon = findDebugIcon("ytmusic");
                btn->setIcon(loadIconSafe(!ytIcon.isEmpty() ? ytIcon : (QCoreApplication::applicationDirPath() + "/ytmusic.png")));
            } else if (isExeOrLnk) {
#ifdef Q_OS_WIN
                QImage shellImg = extractShellIconImage(iconPath, 64);
                if (!shellImg.isNull()) {
                    btn->setIcon(QIcon(QPixmap::fromImage(shellImg)));
                } else {
                    QFileIconProvider iconProvider;
                    btn->setIcon(iconProvider.icon(QFileInfo(iconPath)));
                }
#endif
            } else {
                btn->setIcon(loadIconSafe(iconPath));
            }
        } else {
            btn->setIcon(QIcon());
        }
    }

    QComboBox* encCombos[4] = {cmbEnc1, cmbEnc2, cmbEnc3, cmbEnc4};
    QString defaultEncData[4] = {"VOL_GENERAL", "VOL_MIC", "BRIGHTNESS", "ZOOM"};

    for (int i = 0; i < 4; ++i) {
        QComboBox *cmb = encCombos[i];
        cmb->blockSignals(true);
        QString savedData = settings.value(QString("enc_%1_data").arg(i + 1), defaultEncData[i]).toString();
        QString savedLabel = settings.value(QString("enc_%1_label").arg(i + 1), "").toString();

        int idx = cmb->findData(savedData);
        if (idx == -1 && savedData.endsWith(".exe", Qt::CaseInsensitive) && !savedLabel.isEmpty()) {
            QString debugPng = findDebugIcon(savedLabel);
            QIcon appIcon = !debugPng.isEmpty() ? loadIconSafe(debugPng) : QIcon();
            cmb->addItem(appIcon, savedLabel, savedData);
            idx = cmb->findData(savedData);
        }
        if (idx != -1) {
            cmb->setCurrentIndex(idx);
        }
        cmb->blockSignals(false);
    }

    settings.endGroup();

    if (currentSelectedButton) {
        txtTitle->setText(currentSelectedButton->text());
        txtExecPath->setText(currentSelectedButton->execPath);
        txtIconPath->setText(currentSelectedButton->iconPath);
    }

    if (syncToDevice) {
        syncCurrentProfileToDevice();
    }
}

void MainWindow::syncCurrentProfileToDevice() {
    if (serialPort && serialPort->isOpen()) {
        QString profCmd = QString("SET_PROFILE||%1\n").arg(currentProfile);
        serialPort->write(profCmd.toUtf8());

        int visibleBtns = qMin(8, deckButtons.size());
        for (int i = 0; i < visibleBtns; ++i) {
            DeckButton *btn = deckButtons[i];
            bool hasApp = !btn->execPath.isEmpty() || !btn->icon().isNull();
            QString title = hasApp ? btn->text() : "";
            QString payload = QString("SET_BTN||%1||%2\n").arg(btn->id).arg(title);
            serialPort->write(payload.toUtf8());
        }

        QComboBox* encCombos[4] = {cmbEnc1, cmbEnc2, cmbEnc3, cmbEnc4};
        for (int i = 0; i < 4; ++i) {
            QString action = encCombos[i]->currentData().toString();
            QString nameToSend = action.endsWith(".exe", Qt::CaseInsensitive)
                                     ? encCombos[i]->currentText()
                                     : action;
            QString payload = QString("SET_ENC||%1||%2\n").arg(i + 1).arg(nameToSend);
            serialPort->write(payload.toUtf8());
        }
        serialPort->waitForBytesWritten(50);

        sendSystemTelemetry();
    }

    if (tcpProfileSyncTimer) {
        tcpProfileSyncTimer->start(35);
    } else {
        syncCurrentProfileIconsOverTcp();
    }
}

void MainWindow::initIconTcpClient() {
    iconTcpSocket = new QTcpSocket(this);

    tcpConnectTimeoutTimer = new QTimer(this);
    tcpConnectTimeoutTimer->setSingleShot(true);
    connect(tcpConnectTimeoutTimer, &QTimer::timeout, this, &MainWindow::onTcpConnectTimeout);

    tcpIdleCloseTimer = new QTimer(this);
    tcpIdleCloseTimer->setSingleShot(true);
    connect(tcpIdleCloseTimer, &QTimer::timeout, this, &MainWindow::onTcpIdleClose);

    tcpProfileSyncTimer = new QTimer(this);
    tcpProfileSyncTimer->setSingleShot(true);
    connect(tcpProfileSyncTimer, &QTimer::timeout, this, &MainWindow::syncCurrentProfileIconsOverTcp);

    connect(iconTcpSocket, &QTcpSocket::connected, this, &MainWindow::onTcpSocketConnected);
    connect(iconTcpSocket, &QTcpSocket::bytesWritten, this, &MainWindow::onTcpSocketBytesWritten);
    connect(iconTcpSocket, &QAbstractSocket::errorOccurred, this, &MainWindow::onTcpSocketError);
    connect(iconTcpSocket, &QTcpSocket::disconnected, this, [this]() {
        tcpSendingCurrent = false;
        tcpBytesRemaining = 0;
        if (!tcpIconQueue.isEmpty()) {
            startNextTcpTransfer();
        }
    });
}

QImage MainWindow::resolveButtonImage(DeckButton *btn, int targetSize) const {
    if (!btn) return QImage();
    bool hasApp = !btn->execPath.isEmpty() || !btn->icon().isNull();
    if (!hasApp) return QImage();

    QImage img;
    QString iconStr = btn->iconPath.trimmed();
    bool isExeOrLnk = iconStr.endsWith(".exe", Qt::CaseInsensitive) ||
                      iconStr.endsWith(".lnk", Qt::CaseInsensitive);

    if (!iconStr.isEmpty() && !isExeOrLnk && QFile::exists(iconStr)) {
        img = loadRawImageFile(iconStr);
    }
    if (img.isNull() &&
        (iconStr.contains("YouTube Music", Qt::CaseInsensitive) ||
         btn->text().contains("YouTube Music", Qt::CaseInsensitive))) {
        img = loadRawImageFile(findDebugIcon("ytmusic"));
    }
    if (img.isNull()) {
        QString debugPng = findDebugIcon(btn->text());
        if (!debugPng.isEmpty()) {
            img = loadRawImageFile(debugPng);
        }
    }
#ifdef Q_OS_WIN
    if (img.isNull()) {
        QString shellTarget = !iconStr.isEmpty() ? iconStr : btn->execPath.trimmed();
        if (!shellTarget.isEmpty() &&
            (shellTarget.endsWith(".exe", Qt::CaseInsensitive) ||
             shellTarget.endsWith(".lnk", Qt::CaseInsensitive) ||
             QFile::exists(shellTarget))) {
            img = extractShellIconImage(shellTarget, targetSize);
        }
    }
#endif
    if (img.isNull() && !btn->icon().isNull()) {
        img = btn->icon().pixmap(128, 128).toImage();
    }

    return prepareTransparentIcon(img, targetSize);
}

QImage MainWindow::resolveEncoderImage(QComboBox *cmb, int targetSize) const {
    if (!cmb) return QImage();
    QString data = cmb->currentData().toString();
    if (data.isEmpty() || data == "NONE") return QImage();

    QImage img;
    bool isSystemAction = (data == "VOL_GENERAL" || data == "VOL_MIC" ||
                           data == "BRIGHTNESS" || data == "ZOOM");
    if (isSystemAction) {
        QString debugPng = findDebugIcon(data);
        if (!debugPng.isEmpty()) {
            img = loadRawImageFile(debugPng);
        }
    } else {
        QString key = data.endsWith(".exe", Qt::CaseInsensitive) ? cmb->currentText() : data;
        QString debugPng = findDebugIcon(key);
        if (!debugPng.isEmpty()) {
            img = loadRawImageFile(debugPng);
        }
        if (img.isNull()) {
            QIcon ico = cmb->itemIcon(cmb->currentIndex());
            if (!ico.isNull()) {
                img = ico.pixmap(128, 128).toImage();
            }
        }
    }

    return prepareTransparentIcon(img, targetSize);
}

void MainWindow::sendButtonIconOverTcp(DeckButton *btn) {
    if (!btn || btn->id < 1 || btn->id > 8) return;
    QImage img = resolveButtonImage(btn, 55);
    if (!img.isNull()) {
        enqueueTcpImage('B', btn->id, btn->text(), img, 55);
    }
}

void MainWindow::sendEncoderIconOverTcp(int encoderId, QComboBox *cmb) {
    if (!cmb || encoderId < 1 || encoderId > 4) return;
    QString action = cmb->currentData().toString();
    if (action.isEmpty() || action == "NONE") return;

    QString nameToSend = action.endsWith(".exe", Qt::CaseInsensitive)
                             ? cmb->currentText()
                             : action;
    QImage img = resolveEncoderImage(cmb, 38);
    if (!img.isNull()) {
        enqueueTcpImage('E', encoderId, nameToSend, img, 38);
    }
}

void MainWindow::syncCurrentProfileIconsOverTcp() {
    int visibleBtns = qMin(8, deckButtons.size());
    for (int i = 0; i < visibleBtns; ++i) {
        sendButtonIconOverTcp(deckButtons[i]);
    }
    QComboBox* encCombos[4] = {cmbEnc1, cmbEnc2, cmbEnc3, cmbEnc4};
    for (int i = 0; i < 4; ++i) {
        sendEncoderIconOverTcp(i + 1, encCombos[i]);
    }
}

void MainWindow::enqueueTcpImage(char type, int id, const QString &name, const QImage &img, int targetSize) {
    if (!iconTcpSocket || img.isNull() || name.trimmed().isEmpty()) return;

    QImage scaledImg = prepareTransparentIcon(img, targetSize);
    if (scaledImg.isNull()) {
        return;
    }

    QByteArray pngBytes;
    QBuffer buffer(&pngBytes);
    buffer.open(QIODevice::WriteOnly);
    if (!scaledImg.save(&buffer, "PNG") || pngBytes.isEmpty()) {
        return;
    }

    quint8 uid = static_cast<quint8>(id);
    int startIdx = tcpSendingCurrent ? 1 : 0;
    for (int i = startIdx; i < tcpIconQueue.size(); ++i) {
        if (tcpIconQueue[i].type == type && tcpIconQueue[i].id == uid) {
            tcpIconQueue[i].name = name;
            tcpIconQueue[i].pngBytes = pngBytes;
            startNextTcpTransfer();
            return;
        }
    }

    PendingTcpIcon item;
    item.type = type;
    item.id = uid;
    item.name = name;
    item.pngBytes = pngBytes;
    tcpIconQueue.enqueue(item);
    startNextTcpTransfer();
}

void MainWindow::startNextTcpTransfer() {
    if (!iconTcpSocket) return;

    if (tcpIconQueue.isEmpty()) {
        if (iconTcpSocket->state() == QAbstractSocket::ConnectedState && tcpIdleCloseTimer) {
            tcpIdleCloseTimer->start(600);
        }
        return;
    }

    if (tcpIdleCloseTimer) tcpIdleCloseTimer->stop();

    QAbstractSocket::SocketState st = iconTcpSocket->state();
    if (st == QAbstractSocket::UnconnectedState) {
        tcpSendingCurrent = false;
        tcpBytesRemaining = 0;
        if (tcpConnectTimeoutTimer) tcpConnectTimeoutTimer->start(1500);
        iconTcpSocket->connectToHost(QStringLiteral("192.168.7.2"), 5555);
        return;
    }

    if (st == QAbstractSocket::HostLookupState || st == QAbstractSocket::ConnectingState) {
        return;
    }

    if (st == QAbstractSocket::ConnectedState && !tcpSendingCurrent) {
        const PendingTcpIcon &item = tcpIconQueue.head();
        QByteArray nameUtf8 = item.name.toUtf8();
        if (nameUtf8.size() > 256) {
            nameUtf8.truncate(256);
        }

        QByteArray pkt;
        pkt.reserve(12 + nameUtf8.size() + item.pngBytes.size());
        pkt.append("SDIC", 4);
        pkt.append(item.type);
        pkt.append(static_cast<char>(item.id));
        quint16 nameLen = static_cast<quint16>(nameUtf8.size());
        pkt.append(static_cast<char>((nameLen >> 8) & 0xFF));
        pkt.append(static_cast<char>(nameLen & 0xFF));
        pkt.append(nameUtf8);
        quint32 pngLen = static_cast<quint32>(item.pngBytes.size());
        pkt.append(static_cast<char>((pngLen >> 24) & 0xFF));
        pkt.append(static_cast<char>((pngLen >> 16) & 0xFF));
        pkt.append(static_cast<char>((pngLen >>  8) & 0xFF));
        pkt.append(static_cast<char>(pngLen & 0xFF));
        pkt.append(item.pngBytes);

        tcpSendingCurrent = true;
        tcpBytesRemaining = pkt.size();
        qint64 written = iconTcpSocket->write(pkt);
        if (written < 0) {
            onTcpSocketError(iconTcpSocket->error());
        }
    }
}

void MainWindow::onTcpSocketConnected() {
    if (tcpConnectTimeoutTimer) tcpConnectTimeoutTimer->stop();
    startNextTcpTransfer();
}

void MainWindow::onTcpSocketBytesWritten(qint64 bytes) {
    if (!tcpSendingCurrent) return;
    tcpBytesRemaining -= bytes;
    if (tcpBytesRemaining <= 0 && iconTcpSocket && iconTcpSocket->bytesToWrite() == 0) {
        tcpSendingCurrent = false;
        tcpBytesRemaining = 0;
        if (!tcpIconQueue.isEmpty()) {
            tcpIconQueue.dequeue();
        }
        startNextTcpTransfer();
    }
}

void MainWindow::onTcpSocketError(QAbstractSocket::SocketError err) {
    if (err == QAbstractSocket::RemoteHostClosedError && !tcpSendingCurrent) {
        return;
    }
    if (tcpConnectTimeoutTimer) tcpConnectTimeoutTimer->stop();
    if (tcpIdleCloseTimer) tcpIdleCloseTimer->stop();
    tcpSendingCurrent = false;
    tcpBytesRemaining = 0;
    tcpIconQueue.clear();
    if (iconTcpSocket) {
        iconTcpSocket->abort();
    }
}

void MainWindow::onTcpConnectTimeout() {
    if (iconTcpSocket && iconTcpSocket->state() != QAbstractSocket::ConnectedState) {
        onTcpSocketError(QAbstractSocket::SocketTimeoutError);
    }
}

void MainWindow::onTcpIdleClose() {
    if (tcpIconQueue.isEmpty() && iconTcpSocket &&
        iconTcpSocket->state() == QAbstractSocket::ConnectedState) {
        iconTcpSocket->disconnectFromHost();
    }
}

void MainWindow::refreshAudioApps() {
    QString sel1 = cmbEnc1->currentData().toString(); QString sel2 = cmbEnc2->currentData().toString();
    QString sel3 = cmbEnc3->currentData().toString(); QString sel4 = cmbEnc4->currentData().toString();

    cmbEnc1->blockSignals(true); cmbEnc2->blockSignals(true); cmbEnc3->blockSignals(true); cmbEnc4->blockSignals(true);
    cmbEnc1->clear(); cmbEnc2->clear(); cmbEnc3->clear(); cmbEnc4->clear();

    QStyle* style = QApplication::style();
    QString volPath = findDebugIcon("vol");
    QString micPath = findDebugIcon("mic");
    QString briPath = findDebugIcon("brightness");
    QString zoomPath = findDebugIcon("zoom");

    QIcon iconSpeaker = !volPath.isEmpty() ? loadIconSafe(volPath) : style->standardIcon(QStyle::SP_MediaVolume);
    QIcon iconMic     = !micPath.isEmpty() ? loadIconSafe(micPath) : style->standardIcon(QStyle::SP_MediaVolume);
    QIcon iconScreen  = !briPath.isEmpty() ? loadIconSafe(briPath) : style->standardIcon(QStyle::SP_DesktopIcon);
    QIcon iconZoom    = !zoomPath.isEmpty() ? loadIconSafe(zoomPath) : QIcon();

    auto addBaseOptions = [&](QComboBox* cmb) {
        cmb->addItem(QIcon(), "Nada (Desactivado)", "NONE");
        cmb->addItem(iconSpeaker, "Volumen General", "VOL_GENERAL");
        cmb->addItem(iconMic, "Volumen Micrófono", "VOL_MIC");
        cmb->addItem(iconScreen, "Brillo de Pantalla", "BRIGHTNESS");
        cmb->addItem(iconZoom, "Zoom In/Out", "ZOOM");
    };

    addBaseOptions(cmbEnc1); addBaseOptions(cmbEnc2); addBaseOptions(cmbEnc3); addBaseOptions(cmbEnc4);

#ifdef Q_OS_WIN
    QList<AudioApp> dynamicApps = getActiveAudioApps();
    for (const AudioApp& app : dynamicApps) {
        cmbEnc1->addItem(app.icon, app.displayName, app.exeName);
        cmbEnc2->addItem(app.icon, app.displayName, app.exeName);
        cmbEnc3->addItem(app.icon, app.displayName, app.exeName);
        cmbEnc4->addItem(app.icon, app.displayName, app.exeName);
    }
#endif

    auto restore = [](QComboBox* cmb, const QString& data, int defIndex) {
        int idx = cmb->findData(data);
        if (idx != -1) cmb->setCurrentIndex(idx); else cmb->setCurrentIndex(defIndex);
    };

    restore(cmbEnc1, sel1, 1); restore(cmbEnc2, sel2, 2); restore(cmbEnc3, sel3, 3); restore(cmbEnc4, sel4, 4);

    cmbEnc1->blockSignals(false); cmbEnc2->blockSignals(false); cmbEnc3->blockSignals(false); cmbEnc4->blockSignals(false);
}

void MainWindow::sendEncoderIcon(int encoderId, QComboBox *cmb) {
    if (!cmb) return;

    QString action = cmb->currentData().toString();
    QString nameToSend = action;
    if (action.endsWith(".exe", Qt::CaseInsensitive)) {
        nameToSend = cmb->currentText();
    }

    if (serialPort && serialPort->isOpen()) {
        QString payload = QString("SET_ENC||%1||%2\n").arg(encoderId).arg(nameToSend);
        serialPort->write(payload.toUtf8());
        serialPort->waitForBytesWritten(50);
    }

    sendEncoderIconOverTcp(encoderId, cmb);
}

void MainWindow::initSerialPort() {
    serialPort = new QSerialPort(this);
    serialPort->setPortName("COM4");
    serialPort->setBaudRate(QSerialPort::Baud115200);

    connect(serialPort, &QSerialPort::readyRead, this, &MainWindow::onSerialReadyRead);
    connect(serialPort, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError err) {
        if (err == QSerialPort::ResourceError || err == QSerialPort::DeviceNotFoundError) {
            serialPort->close();
            lblSerialStatus->setText("USB: BeagleBone desconectada (Reconectando...)");
            lblSerialStatus->setStyleSheet("color: #ff4c4c; font-weight: bold; font-size: 12px;");
        }
    });

    serialReconnectTimer = new QTimer(this);
    connect(serialReconnectTimer, &QTimer::timeout, this, &MainWindow::ensureSerialConnected);
    serialReconnectTimer->start(2000);

    ensureSerialConnected();
}

void MainWindow::ensureSerialConnected() {
    if (serialPort->isOpen()) return;

    serialPort->setPortName("COM4");
    if (serialPort->open(QIODevice::ReadWrite)) {
        serialPort->setDataTerminalReady(true);
        lblSerialStatus->setText("USB: BeagleBone Conectada (COM4)");
        lblSerialStatus->setStyleSheet("color: #00e676; font-weight: bold; font-size: 12px;");
        syncCurrentProfileToDevice();
    } else {
        lblSerialStatus->setText("USB: Esperando BeagleBone en COM4...");
        lblSerialStatus->setStyleSheet("color: #ff9800; font-weight: bold; font-size: 12px;");
    }
}

void MainWindow::onSerialReadyRead() {
    while (serialPort->canReadLine()) {
        QString line = QString::fromUtf8(serialPort->readLine()).trimmed();

        if (line == "DEVICE:STREAMDECK_OK") {
            syncCurrentProfileToDevice();
        }
        else if (line == "AUDIO:NEXT") {
#ifdef Q_OS_WIN
            cycleAudioOutputDevice();
            sendSystemTelemetry();
#endif
        }
        else if (line.startsWith("BTN:")) {
            int btnId = line.mid(4).toInt();
            if (btnId >= 1 && btnId <= deckButtons.size()) {
                DeckButton *targetBtn = deckButtons[btnId - 1];
                if (!targetBtn->execPath.isEmpty()) {
#ifdef Q_OS_WIN
                    openOrFocusApp(targetBtn->execPath, targetBtn->text());
#endif
                }
            }
        }
        else if (line.startsWith("REQ_ICON||")) {
            QStringList parts = line.split("||");
            if (parts.size() >= 4) {
                QString type = parts[1];
                int id = parts[2].toInt();
                if (type == "BTN" && id >= 1 && id <= 8 && id <= deckButtons.size()) {
                    sendButtonIconOverTcp(deckButtons[id - 1]);
                } else if (type == "ENC") {
                    QComboBox *cmb = nullptr;
                    if (id == 1) cmb = cmbEnc1;
                    else if (id == 2) cmb = cmbEnc2;
                    else if (id == 3) cmb = cmbEnc3;
                    else if (id == 4) cmb = cmbEnc4;
                    if (cmb) sendEncoderIconOverTcp(id, cmb);
                }
            }
        }
        else if (line.startsWith("ENC")) {
            QStringList parts = line.split(":");
            if (parts.size() == 2) {
                QString hwEncoder = parts[0];
                QString action = parts[1];
                QString actionSelected = "NONE";

                if (hwEncoder == "ENC1") actionSelected = cmbEnc1->currentData().toString();
                else if (hwEncoder == "ENC2") actionSelected = cmbEnc2->currentData().toString();
                else if (hwEncoder == "ENC3") actionSelected = cmbEnc3->currentData().toString();
                else if (hwEncoder == "ENC4") actionSelected = cmbEnc4->currentData().toString();

                if (action == "UP" || action == "DOWN") {
                    int diff = (action == "UP") ? 1 : -1;

#ifdef Q_OS_WIN
                    if (actionSelected == "VOL_GENERAL") {
                        if (diff > 0) { keybd_event(VK_VOLUME_UP, 0, 0, 0); keybd_event(VK_VOLUME_UP, 0, KEYEVENTF_KEYUP, 0); }
                        else { keybd_event(VK_VOLUME_DOWN, 0, 0, 0); keybd_event(VK_VOLUME_DOWN, 0, KEYEVENTF_KEYUP, 0); }
                    }
                    else if (actionSelected == "VOL_MIC") {
                        changeMicrophoneVolume(diff);
                        sendSystemTelemetry();
                    }
                    else if (actionSelected == "ZOOM") {
                        INPUT inputs[4] = {}; inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_CONTROL; inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = (diff > 0) ? VK_ADD : VK_SUBTRACT; inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = (diff > 0) ? VK_ADD : VK_SUBTRACT; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP; inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_CONTROL; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP; SendInput(4, inputs, sizeof(INPUT));
                    } else if (actionSelected == "BRIGHTNESS") {
                        static int currentVirtualBrightness = 50; currentVirtualBrightness += (diff * 5);
                        if(currentVirtualBrightness > 100) currentVirtualBrightness = 100;
                        if(currentVirtualBrightness < 0) currentVirtualBrightness = 0;
                        QString cmd = QString("powershell -Command \"(Get-WmiObject -Namespace root/WMI -Class WmiMonitorBrightnessMethods).WmiSetBrightness(1, %1)\"").arg(currentVirtualBrightness);
                        QProcess::startDetached(cmd);
                    } else if (actionSelected.endsWith(".exe", Qt::CaseInsensitive)) {
                        changeAppVolume(actionSelected, diff);
                    }
#endif
                }
                else if (action == "MUTE") {
#ifdef Q_OS_WIN
                    if (actionSelected == "VOL_GENERAL") { keybd_event(VK_VOLUME_MUTE, 0, 0, 0); keybd_event(VK_VOLUME_MUTE, 0, KEYEVENTF_KEYUP, 0); }
                    else if (actionSelected == "VOL_MIC") {
                        toggleMicrophoneMute();
                        sendSystemTelemetry();
                    }
                    else if (actionSelected.compare("discord.exe", Qt::CaseInsensitive) == 0) { INPUT ip; ip.type = INPUT_KEYBOARD; ip.ki.wScan = 0; ip.ki.time = 0; ip.ki.dwExtraInfo = 0; ip.ki.wVk = VK_F12; ip.ki.dwFlags = 0; SendInput(1, &ip, sizeof(INPUT)); ip.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &ip, sizeof(INPUT)); }
                    else if (actionSelected.endsWith(".exe", Qt::CaseInsensitive)) { toggleAppMute(actionSelected); }
#endif
                }
            }
        }
    }
}

void MainWindow::onDeckButtonClicked(int id) {
    currentSelectedButton = deckButtons[id - 1];
    lblSelectedBtn->setText(QString("Editando: Botón %1").arg(id));
    txtTitle->setText(currentSelectedButton->text());
    txtExecPath->setText(currentSelectedButton->execPath);
    txtIconPath->setText(currentSelectedButton->iconPath);

    for(DeckButton* b : deckButtons) {
        b->setProperty("selected", false);
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
    currentSelectedButton->setProperty("selected", true);
    currentSelectedButton->style()->unpolish(currentSelectedButton);
    currentSelectedButton->style()->polish(currentSelectedButton);
}

void MainWindow::onBrowseIconPath() {
    QString filePath = QFileDialog::getOpenFileName(this, "Seleccionar Ícono Manual", "", "Imágenes (*.png *.jpg *.jpeg *.svg *.ico)");
    if (!filePath.isEmpty()) txtIconPath->setText(filePath);
}

void MainWindow::onSaveConfig() {
    if (!currentSelectedButton) return;

    currentSelectedButton->execPath = txtExecPath->text();
    currentSelectedButton->iconPath = txtIconPath->text();
    currentSelectedButton->setText(txtTitle->text());

    QString iconStr = currentSelectedButton->iconPath;
    if (!iconStr.isEmpty()) {
        bool isExeOrLnk = iconStr.endsWith(".exe", Qt::CaseInsensitive) ||
                          iconStr.endsWith(".lnk", Qt::CaseInsensitive);
        QString debugPng = findDebugIcon(txtTitle->text());
        if (!isExeOrLnk && QFile::exists(iconStr)) {
            currentSelectedButton->setIcon(loadIconSafe(iconStr));
        } else if (!debugPng.isEmpty()) {
            currentSelectedButton->setIcon(loadIconSafe(debugPng));
        } else if (iconStr.contains("YouTube Music", Qt::CaseInsensitive) || txtTitle->text().contains("YouTube Music", Qt::CaseInsensitive)) {
            QString ytIcon = findDebugIcon("ytmusic");
            currentSelectedButton->setIcon(loadIconSafe(!ytIcon.isEmpty() ? ytIcon : (QCoreApplication::applicationDirPath() + "/ytmusic.png")));
        } else if (isExeOrLnk) {
#ifdef Q_OS_WIN
            QImage shellImg = extractShellIconImage(iconStr, 64);
            if (!shellImg.isNull()) {
                currentSelectedButton->setIcon(QIcon(QPixmap::fromImage(shellImg)));
            } else {
                QFileIconProvider iconProvider;
                currentSelectedButton->setIcon(iconProvider.icon(QFileInfo(iconStr)));
            }
#endif
        } else {
            currentSelectedButton->setIcon(loadIconSafe(iconStr));
        }
    } else {
        currentSelectedButton->setIcon(QIcon());
    }

    bool hasApp = !currentSelectedButton->execPath.isEmpty() || !currentSelectedButton->icon().isNull();
    if (serialPort && serialPort->isOpen()) {
        QString title = hasApp ? txtTitle->text() : "";
        QString payload = QString("SET_BTN||%1||%2\n").arg(currentSelectedButton->id).arg(title);
        serialPort->write(payload.toUtf8());
        serialPort->waitForBytesWritten(50);
    }
    if (hasApp) {
        sendButtonIconOverTcp(currentSelectedButton);
    }
}

void MainWindow::onClearConfig() {
    if (currentSelectedButton) {
        currentSelectedButton->execPath.clear();
        currentSelectedButton->iconPath.clear();
        currentSelectedButton->setText(QString("Botón %1").arg(currentSelectedButton->id));
        currentSelectedButton->setIcon(QIcon());

        txtExecPath->clear();
        txtIconPath->clear();
        txtTitle->setText(currentSelectedButton->text());

        if (serialPort && serialPort->isOpen()) {
            QString payload = QString("SET_BTN||%1||\n").arg(currentSelectedButton->id);
            serialPort->write(payload.toUtf8());
            serialPort->waitForBytesWritten(50);
        }
    }
}

void MainWindow::applyStyles() {
    this->setStyleSheet(
        "QMainWindow { background-color: #181818; }"
        "QLabel { color: #cccccc; }"
        "QLineEdit { background-color: #252525; color: white; border: 1px solid #3a3a3a; border-radius: 6px; padding: 6px; }"

        "#ProfileBar { background-color: #1c1c1c; border: 1px solid #333333; border-radius: 6px; }"

        "QPushButton { background-color: #333333; color: white; border: 1px solid #444444; border-radius: 6px; font-weight: bold; }"
        "QPushButton:hover { background-color: #444444; border: 1px solid #666666; }"
        "QPushButton:pressed { background-color: #222222; }"

        "QPushButton#btnSaveProfile { background-color: #00897b; border: 1px solid #00695c; font-size: 11px; }"
        "QPushButton#btnSaveProfile:hover { background-color: #00695c; }"

        "QPushButton#btnSave { background-color: #0078d7; border: 1px solid #005a9e; }"
        "QPushButton#btnSave:hover { background-color: #005a9e; }"
        "QPushButton#btnClear { background-color: #b00020; border: 1px solid #8b0000; }"
        "QPushButton#btnClear:hover { background-color: #8b0000; }"

        "DeckButton { background-color: #202020; color: #a0a0a0; border: 2px solid #2a2a2a; border-radius: 12px; font-size: 11px; font-weight: bold; padding-top: 8px; }"
        "DeckButton:hover { border: 2px solid #555555; color: white; }"
        "DeckButton[selected=\"true\"] { border: 2px solid #00b4d8; background-color: #1a2a3a; }"

        "QTabWidget::pane { border: 1px solid #333333; border-radius: 4px; background: #1c1c1c; }"
        "QTabBar::tab { background: #252525; color: #a0a0a0; padding: 8px 15px; border-top-left-radius: 4px; border-top-right-radius: 4px; margin-right: 2px; }"
        "QTabBar::tab:selected { background: #1c1c1c; color: #00b4d8; font-weight: bold; border-bottom: 2px solid #00b4d8; }"
        "QTabBar::tab:hover { background: #333333; color: white; }"

        "QComboBox { background: #252525; color: white; border: 1px solid #3a3a3a; border-radius: 6px; padding: 5px 10px; }"
        "QComboBox::drop-down { border-left: 1px solid #3a3a3a; width: 25px; }"
        "QComboBox QAbstractItemView { background: #252525; color: white; border: 1px solid #3a3a3a; selection-background-color: #00b4d8; }"
        );
}