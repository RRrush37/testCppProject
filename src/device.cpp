#include "device.h"
#define SIMULATE_FOUND
#include <stdio.h>
#include <string.h>

#if defined(WIN32)
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <tchar.h>
#include <vector>
#pragma comment(lib, "SetupAPI.lib")
#elif defined(OSX) || defined(LINUX)
#include <fcntl.h>
#include <termios.h>
#include <sys/select.h>
#include <glob.h>
#endif

// ---------- 共用：睡眠 ----------
#if defined(WIN32)
#define msleep(ms) Sleep(ms)
#else
static inline void msleep(unsigned ms) {
    struct timespec ts { (time_t)(ms / 1000), (long)((ms % 1000) * 1000000) };
    nanosleep(&ts, nullptr);
}
#endif

// ---------- 全域 handle ----------
#if defined(WIN32)
static HANDLE g_dev = INVALID_HANDLE_VALUE;
#else
static int g_dev = -1;
#endif

// ---------- 共用：裝置開啟/關閉 ----------
static void close_dev() {
#if defined(WIN32)
    if (g_dev != INVALID_HANDLE_VALUE) { CloseHandle(g_dev); g_dev = INVALID_HANDLE_VALUE; }
#else
    if (g_dev >= 0) { close(g_dev); g_dev = -1; }
#endif
}

// ---------- macOS/Linux：列舉與初始化 ----------
#if defined(OSX) || defined(LINUX)

static bool enumerate_ports(char out[][256], int& count) {
    count = 0;
    glob_t g{};
#if defined(OSX)
    const char* pattern = "/dev/cu.usb*";
#else
    const char* pattern = "/dev/ttyACM*";
#endif
    if (glob(pattern, 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc && count < 32; ++i) {
            snprintf(out[count++], 256, "%s", g.gl_pathv[i]);
        }
    }
    globfree(&g);
    return count > 0;
}

static bool init_termios(int fd) {
    struct termios opt {};
    if (tcgetattr(fd, &opt) != 0) return false;
    cfmakeraw(&opt);
    opt.c_cflag |= (CLOCAL | CREAD);
    opt.c_cflag &= ~CRTSCTS;
    opt.c_cflag &= ~CSIZE;
    opt.c_cflag |= CS8;
    cfsetispeed(&opt, B115200);
    cfsetospeed(&opt, B115200);
    return (tcsetattr(fd, TCSANOW, &opt) == 0);
}

#endif // POSIX

// ---------- 封裝 Write/Read ----------
int _WriteCOMPort(int n, BYTE* data, bool synchronous) {
#if defined(WIN32)
    if (g_dev == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    if (synchronous) {
        if (!WriteFile(g_dev, data, (DWORD)n, &written, nullptr)) return 0;
        return (int)written;
    }
    else {
        OVERLAPPED ov{}; ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (!WriteFile(g_dev, data, (DWORD)n, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) {
            CloseHandle(ov.hEvent); return 0;
        }
        GetOverlappedResult(g_dev, &ov, &written, TRUE);
        CloseHandle(ov.hEvent);
        return (int)written;
    }
#else
    if (g_dev < 0) return 0;
    ssize_t w = write(g_dev, data, n);
    return (w > 0) ? (int)w : 0;
#endif
}

int _ReadCOMPort(int n, BYTE* buf) {
#if defined(WIN32)
    if (g_dev == INVALID_HANDLE_VALUE) return 0;
    DWORD rd = 0;
    OVERLAPPED ov{}; ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!ReadFile(g_dev, buf, (DWORD)n, &rd, &ov) && GetLastError() != ERROR_IO_PENDING) {
        CloseHandle(ov.hEvent); return 0;
    }
    GetOverlappedResult(g_dev, &ov, &rd, TRUE);
    CloseHandle(ov.hEvent);
    return (int)rd;
#else
    if (g_dev < 0) return 0;
    ssize_t r = read(g_dev, buf, n);
    return (r > 0) ? (int)r : 0;
#endif
}

// ---------- 小握手（可換成你的 0xAA / "SECG"） ----------
static bool probe_device() {
    BYTE ping = 0xAA;
    if (_WriteCOMPort(1, &ping, true) != 1) return false;
    msleep(5);
    BYTE buf[36]{ 0 };
    int got = _ReadCOMPort(36, buf);
    return (got >= 4 && memcmp(buf, "SECG", 4) == 0);
}

// ---------- DeviceConnect ----------
BOOL DeviceConnect(FuncPtrCOMStringCB foundCB, int nPortNumber, int retry) {
#ifdef SIMULATE_FOUND
    // 模擬找到裝置，直接呼叫 callback 並視為連線成功
#if defined(WIN32)
    static char fakePort[] = "COM3";
#elif defined(OSX)
    static char fakePort[] = "/dev/cu.usbmodem1101";
#else
    static char fakePort[] = "/dev/ttyACM0";
#endif

    if (!foundCB || foundCB(fakePort)) {
        // 標記為「已開啟」
#if defined(WIN32)
        g_dev = (HANDLE)1;
#else
        g_dev = 1;
#endif
        return TRUE;
    }
    return FALSE; // callback 若回傳 false 就當作放棄
#endif
    (void)nPortNumber; // 這版不強制 COM 號/編號
    for (int t = 0; t < retry; ++t) {
#if defined(WIN32)
        // 1) 列舉所有帶 "COM" 的裝置介面
        HDEVINFO info = SetupDiGetClassDevs(&GUID_DEVINTERFACE_COMPORT, NULL, NULL,
            DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (info == INVALID_HANDLE_VALUE) return FALSE;

        SP_DEVICE_INTERFACE_DATA ifd{}; ifd.cbSize = sizeof(ifd);
        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(info, NULL, &GUID_DEVINTERFACE_COMPORT, i, &ifd); ++i) {
            // 取 detail 長度
            DWORD req = 0; SetupDiGetDeviceInterfaceDetail(info, &ifd, NULL, 0, &req, NULL);
            std::vector<BYTE> buf(req);
            auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA*>(buf.data());
            det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);
            SP_DEVINFO_DATA dev{}; dev.cbSize = sizeof(dev);
            if (!SetupDiGetDeviceInterfaceDetail(info, &ifd, det, req, NULL, &dev)) continue;

            // 讀 PortName 登錄值（比 FriendlyName 穩）
            HKEY hKey = SetupDiOpenDevRegKey(info, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (hKey == INVALID_HANDLE_VALUE) continue;
            TCHAR portName[64]{ 0 }; DWORD sz = sizeof(portName), type = 0;
            LONG ok = RegQueryValueEx(hKey, TEXT("PortName"), NULL, &type, (LPBYTE)portName, &sz);
            RegCloseKey(hKey);
            if (ok != ERROR_SUCCESS || type != REG_SZ) continue;

            // 開啟 \\.\COMx
            TCHAR path[80];
            _stprintf(path, TEXT("\\\\.\\%s"), portName);
            HANDLE h = CreateFile(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
            if (h == INVALID_HANDLE_VALUE) continue;
            g_dev = h;

            // （可選）設定逾時
            COMMTIMEOUTS to{}; to.ReadIntervalTimeout = MAXDWORD; to.WriteTotalTimeoutConstant = 1000;
            SetCommTimeouts(g_dev, &to);

            // 握手
            if (probe_device()) {
                char comA[32]{ 0 };
#ifdef UNICODE
                wcstombs(comA, portName, sizeof(comA) - 1);
#else
                strncpy(comA, portName, sizeof(comA) - 1);
#endif
                if (!foundCB || foundCB(comA)) return TRUE;
            }
            close_dev();
        }
        SetupDiDestroyDeviceInfoList(info);

#else   // POSIX 分支
        char ports[32][256]; int cnt = 0;
        if (enumerate_ports(ports, cnt)) {
            for (int i = 0; i < cnt; ++i) {
                int fd = open(ports[i], O_RDWR | O_NOCTTY);
                if (fd < 0) continue;
                if (!init_termios(fd)) { close(fd); continue; }
                g_dev = fd;
                if (probe_device()) {
                    if (!foundCB || foundCB(ports[i])) return TRUE;
                }
                close_dev();
            }
        }
#endif

        msleep(RETRY_DELAY);
    }
    return FALSE;
}

void DeviceClose() { close_dev(); }
