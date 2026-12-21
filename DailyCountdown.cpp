// UTF-8, MinGW-w64
// g++ DailyCountdown.cpp -std=c++17 -O2 -s -static -municode -mwindows -o DailyCountdown.exe -lcomdlg32 -lshell32 -lgdi32 -ladvapi32 -luser32
// 时间逻辑自测: g++ -std=c++17 -DTEST_CLOCK DailyCountdown.cpp -o test
#include <cwchar>
#include <cstddef>

constexpr int day = 86400;

// 保留 86400 表示用户选择了 24:00。计算时与 00:00 等价。
int parseTime(const wchar_t* s) {
    const auto n = std::wcslen(s);
    if (n != 5 && n != 8) return -1;
    auto pairAt = [s](int i) {
        auto a = s[i], b = s[i+1];
        if (a < L'0' || a > L'9' || b < L'0' || b > L'9') return -1;
        return int((a-L'0')*10 + b-L'0');
    };
    if (s[2] != L':' || (n == 8 && s[5] != L':')) return -1;
    int h = pairAt(0), m = pairAt(3), sec = n == 8 ? pairAt(6) : 0;
    if (h < 0 || h > 24 || m < 0 || m >= 60 || sec < 0 || sec >= 60) return -1;
    int t = h*3600 + m*60 + sec;
    return t <= day ? t : -1;
}
int remaining(int target, int now) { return (target + day - now) % day; }
void formatTime(int t, wchar_t (&out)[9]) {
    std::swprintf(out, 9, L"%02d:%02d:%02d", t/3600, t/60%60, t%60);
}

#ifdef TEST_CLOCK
#include <cassert>
int main() {
    assert(parseTime(L"24:00") == day && parseTime(L"00:00") == 0);
    assert(parseTime(L"18:30") == 66600);
    const wchar_t* bad[] = {L"",L"24:01",L"24:00:01",L"25:00",L"12:60",L"00:59:60",
        L"1a:00",L"-1:00",L"12:34:5",L"23:59:59 ",L"12-30",L"12:34;56"};
    for (auto s : bad) assert(parseTime(s) == -1);
    for (int i=0; i<=day; ++i) {
        wchar_t buf[9]; formatTime(i,buf);
        assert(parseTime(buf)==i);
        assert(remaining(i,i%day)==0);
        assert(remaining(i,(i+day-1)%day)==1);
        assert(remaining(i,(i+1)%day)==day-1);
        assert(remaining(0,i%day)==remaining(day,i%day));
    }
    assert(remaining(parseTime(L"01:15"),parseTime(L"23:45"))==5400);
}
#else
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>

namespace {
constexpr wchar_t title[] = L"每日倒计时";
constexpr wchar_t key[] = L"Software\\DailyCountdownWin32";
constexpr UINT trayMsg = WM_APP + 1;
enum Command { Edit=100, Top, Task, Caption, Background, BgColor, DigitColor, ResetColors, Pass, Drag, Rescue, Hide, Quit,
               Small=200, Medium, Large, Solid=300, Soft, Faint };
constexpr int scales[] = { 36, 54, 80 };
constexpr BYTE opacity[] = { 255, 204, 153 };
constexpr COLORREF defaultBg = RGB(19,26,38), defaultDigits = RGB(126,239,211);
struct Settings {
    bool background = true;
    COLORREF bg = defaultBg, fg = defaultDigits;
    int target = day, size = 1, alpha = 0;
    bool top = true, task = false, caption = false, pass = false, drag = true;
    int x = 0, y = 0;
} cfg;

// 使用数字颜色的反色作透明色，任何自选数字颜色都不会被抠除。
COLORREF transparentKey() { return cfg.fg ^ 0x00ffffffu; }

NOTIFYICONDATAW tray{};
UINT taskbarCreated;
int leftSeconds = -1, dpi = 96;
HFONT digits;
HWND editor;
bool trayReady;

void settings(bool write) {
    HKEY h;
    if (write) {
        if (RegCreateKeyExW(HKEY_CURRENT_USER,key,0,nullptr,0,KEY_SET_VALUE,
                            nullptr,&h,nullptr) != ERROR_SUCCESS) return;
    } else if (RegOpenKeyExW(HKEY_CURRENT_USER,key,0,KEY_QUERY_VALUE,&h) != ERROR_SUCCESS) return;
    auto value = [=](LPCWSTR name, auto& item, int low=0, int high=1) {
        DWORD v = DWORD(item), type=0, cb=sizeof(v);
        if (write) RegSetValueExW(h,name,0,REG_DWORD,reinterpret_cast<BYTE*>(&v),cb);
        else if (RegQueryValueExW(h,name,nullptr,&type,reinterpret_cast<BYTE*>(&v),&cb)==ERROR_SUCCESS
              && type==REG_DWORD && cb==sizeof(v) && int(v)>=low && int(v)<=high) item=int(v);
    };
    value(L"TargetSeconds",cfg.target,0,day);
    value(L"Size",cfg.size,0,2); value(L"Opacity",cfg.alpha,0,2);
    value(L"Topmost",cfg.top); value(L"Taskbar",cfg.task);
    value(L"BackgroundColor",cfg.bg,0,0xffffff);
    value(L"DigitColor",cfg.fg,0,0xffffff);
    value(L"ShowBackground",cfg.background);
    value(L"Caption",cfg.caption); value(L"ClickThrough",cfg.pass); value(L"Drag",cfg.drag);
    value(L"X",cfg.x,-1000000,1000000); value(L"Y",cfg.y,-1000000,1000000);
    RegCloseKey(h);
}

void tick(HWND w) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    int next = remaining(cfg.target, t.wHour*3600+t.wMinute*60+t.wSecond);
    if (next != leftSeconds) {
        leftSeconds = next;
        InvalidateRect(w,nullptr,FALSE);
    }
    // 每次向下一个系统秒边界对齐，休眠或改时后无需补计时。
    SetTimer(w,1,1005-t.wMilliseconds,nullptr);
}

void refreshTitle(HWND w) {
    wchar_t time[9];
    formatTime(cfg.target,time);
    std::swprintf(tray.szTip,128,L"每日倒计时  ·  每天 %ls",time);
    SetWindowTextW(w,tray.szTip);
    if (trayReady) Shell_NotifyIconW(NIM_MODIFY,&tray);
}

void apply(HWND w, bool center=false) {
    bool visible = IsWindowVisible(w);
    DWORD style = WS_POPUP | (cfg.caption ? WS_CAPTION | WS_SYSMENU : 0);
    DWORD ex = WS_EX_LAYERED | (cfg.task ? WS_EX_APPWINDOW : WS_EX_TOOLWINDOW)
                            | (cfg.pass ? WS_EX_TRANSPARENT : 0);
    // 先隐藏再切换任务栏样式，确保 Explorer 重建对应按钮。
    if (visible) ShowWindow(w,SW_HIDE);
    SetWindowLongPtrW(w,GWL_STYLE,style);
    SetWindowLongPtrW(w,GWL_EXSTYLE,ex);
    SetLayeredWindowAttributes(w,transparentKey(),opacity[cfg.alpha],
                               LWA_ALPHA | (cfg.background ? 0 : LWA_COLORKEY));
    int h=MulDiv(scales[cfg.size],dpi,96);
    if (digits) DeleteObject(digits);
    digits=CreateFontW(-h,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
        // 透明模式下避免抗锯齿混入透明色，产生暗边。
        cfg.background ? ANTIALIASED_QUALITY : NONANTIALIASED_QUALITY,FIXED_PITCH,L"Consolas");
    HDC dc=GetDC(w);
    auto old=SelectObject(dc,digits);
    SIZE sz{};
    GetTextExtentPoint32W(dc,L"00:00:00",8,&sz);
    SelectObject(dc,old);
    ReleaseDC(w,dc);
    RECT r{0,0,sz.cx+h,sz.cy+h/2};
    AdjustWindowRectEx(&r,style,FALSE,ex);
    int width=r.right-r.left, height=r.bottom-r.top;
    POINT p{cfg.x,cfg.y};
    if (center) GetCursorPos(&p);
    MONITORINFO mi{};
    mi.cbSize=sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST),&mi);
    RECT a=mi.rcWork;
    if (center) {
        cfg.x=(a.left+a.right-width)/2;
        cfg.y=(a.top+a.bottom-height)/2;
    }
    if (cfg.x+width>a.right) cfg.x=a.right-width;
    if (cfg.y+height>a.bottom) cfg.y=a.bottom-height;
    if (cfg.x<a.left) cfg.x=a.left;
    if (cfg.y<a.top) cfg.y=a.top;
    SetWindowPos(w,cfg.top ? HWND_TOPMOST : HWND_NOTOPMOST,cfg.x,cfg.y,width,height,
                 SWP_FRAMECHANGED|SWP_NOACTIVATE|(visible ? SWP_SHOWWINDOW : 0));
    InvalidateRect(w,nullptr,FALSE);
}

void paint(HWND w) {
    PAINTSTRUCT ps;
    HDC dc=BeginPaint(w,&ps);
    RECT r;
    GetClientRect(w,&r);
    HDC mem=CreateCompatibleDC(dc);
    HBITMAP bmp=CreateCompatibleBitmap(dc,r.right,r.bottom);
    auto prev=SelectObject(mem,bmp);
    auto old=SelectObject(mem,digits);
    SetDCBrushColor(mem,cfg.background ? cfg.bg : transparentKey());
    FillRect(mem,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    SetBkMode(mem,TRANSPARENT);
    SetTextColor(mem,cfg.fg);
    wchar_t time[9];
    formatTime(leftSeconds,time);
    DrawTextW(mem,time,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
    SelectObject(mem,old); SelectObject(mem,prev);
    DeleteObject(bmp); DeleteDC(mem);
    EndPaint(w,&ps);
}

INT_PTR CALLBACK editProc(HWND d, UINT msg, WPARAM wp, LPARAM) {
    constexpr int field=10;
    if (msg==WM_INITDIALOG) {
        editor=d;
        auto add=[&](LPCWSTR cls,LPCWSTR text,int id,DWORD flags,int x,int y,int width,int height) {
            RECT r{x,y,x+width,y+height};
            MapDialogRect(d,&r);
            HWND c=CreateWindowExW(id==field ? WS_EX_CLIENTEDGE : 0,cls,text,
                WS_CHILD|WS_VISIBLE|flags,r.left,r.top,r.right-r.left,r.bottom-r.top,
                d,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
            SendMessageW(c,WM_SETFONT,SendMessageW(d,WM_GETFONT,0,0),TRUE);
            return c;
        };
        wchar_t time[9]; formatTime(cfg.target,time);
        add(L"STATIC",L"每天的目标时间（HH:mm 或 HH:mm:ss）",0,0,10,9,208,14);
        HWND input=add(L"EDIT",time,field,WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,10,26,198,18);
        add(L"STATIC",L"00:00 和 24:00 均表示午夜。",0,0,10,50,200,14);
        add(L"BUTTON",L"确定",IDOK,WS_TABSTOP|BS_DEFPUSHBUTTON,96,70,53,18);
        add(L"BUTTON",L"取消",IDCANCEL,WS_TABSTOP,155,70,53,18);
        SendMessageW(d,DM_SETDEFID,IDOK,0);
        SetFocus(input);
        SendMessageW(input,EM_SETSEL,0,-1);
        return FALSE;
    }
    if (msg==WM_COMMAND && LOWORD(wp)==IDOK) {
        wchar_t text[32];
        GetDlgItemTextW(d,field,text,32);
        int t=parseTime(text);
        if (t<0) {
            MessageBoxW(d,L"请输入 08:30 或 18:30:15 这样的时间。\n24 点只允许 24:00 或 24:00:00。",
                        title,MB_ICONWARNING);
            SetFocus(GetDlgItem(d,field));
            return TRUE;
        }
        cfg.target=t;
        EndDialog(d,IDOK);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) {
        EndDialog(d,IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

void editTarget(HWND w) {
    // 空白标准对话框模板，控件在 WM_INITDIALOG 创建，不需要 .rc 文件。
    struct alignas(4) Template {
        DLGTEMPLATE dlg;
        WORD menu, cls;
        wchar_t caption[8];
        WORD points;
        wchar_t face[24];
    } t{};
    static_assert(sizeof(DLGTEMPLATE)==18 && offsetof(Template,points)==38 &&
                  offsetof(Template,face)==40 && sizeof(L"设置每日倒计时")==16);
    t.dlg.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER|DS_SETFONT;
    t.dlg.dwExtendedStyle=WS_EX_TOPMOST;
    t.dlg.cx=218; t.dlg.cy=98;
    // 标题恰好 7 个字符加终止符，后面紧接字体大小。
    std::wcscpy(t.caption,L"设置每日倒计时");
    t.points=10;
    std::wcscpy(t.face,L"Microsoft YaHei UI");
    INT_PTR result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.dlg,w,editProc,0);
    editor=nullptr;
    if (result==IDOK) { tick(w); refreshTitle(w); settings(true); }
    if (result==-1) MessageBoxW(w,L"无法打开时间设置。",title,MB_ICONERROR);
}

bool chooseColor(HWND w, COLORREF& color) {
    static COLORREF custom[16] = {defaultDigits,defaultBg,RGB(255,255,255),RGB(255,186,94)};
    CHOOSECOLORW cc{};
    cc.lStructSize=sizeof(cc);
    cc.hwndOwner=w;
    cc.rgbResult=color;
    cc.lpCustColors=custom;
    cc.Flags=CC_FULLOPEN|CC_RGBINIT|CC_ANYCOLOR;
    if (!ChooseColorW(&cc)) return false;
    color=cc.rgbResult & 0xffffffu;
    return true;
}

void menu(HWND w) {
    if (!IsWindowEnabled(w) && !editor) {
        SetForegroundWindow(GetLastActivePopup(w));
        return;
    }
    if (editor) { SetForegroundWindow(editor); return; }
    HMENU m=CreatePopupMenu(), sizes=CreatePopupMenu(), alphas=CreatePopupMenu();
    auto item=[&](int id,LPCWSTR name,bool on=false,bool enabled=true) {
        AppendMenuW(m,MF_STRING|(on ? MF_CHECKED : 0)|(enabled ? 0 : MF_GRAYED),id,name);
    };
    auto separator=[&]() { AppendMenuW(m,MF_SEPARATOR,0,nullptr); };
    wchar_t time[9], label[64]; formatTime(cfg.target,time);
    std::swprintf(label,64,L"设置目标时间…    %ls",time);
    item(Edit,label); SetMenuDefaultItem(m,Edit,FALSE);
    separator();
    item(Top,L"窗口置顶",cfg.top);
    item(Task,L"显示任务栏图标",cfg.task);
    item(Caption,L"显示标题栏",cfg.caption);
    item(Background,L"显示背景",cfg.background);
    item(Pass,L"鼠标穿透",cfg.pass,trayReady);
    item(Drag,L"允许拖动数字区域",cfg.drag,!cfg.pass);
    separator();
    item(BgColor,L"背景颜色…");
    item(DigitColor,L"数字颜色…");
    item(ResetColors,L"恢复默认配色");
    AppendMenuW(sizes,MF_STRING,Small,L"小");
    AppendMenuW(sizes,MF_STRING,Medium,L"中");
    AppendMenuW(sizes,MF_STRING,Large,L"大");
    CheckMenuRadioItem(sizes,Small,Large,Small+cfg.size,MF_BYCOMMAND);
    AppendMenuW(m,MF_POPUP,(UINT_PTR)sizes,L"数字大小");
    AppendMenuW(alphas,MF_STRING,Solid,L"100%");
    AppendMenuW(alphas,MF_STRING,Soft,L"80%");
    AppendMenuW(alphas,MF_STRING,Faint,L"60%");
    CheckMenuRadioItem(alphas,Solid,Faint,Solid+cfg.alpha,MF_BYCOMMAND);
    AppendMenuW(m,MF_POPUP,(UINT_PTR)alphas,L"窗口不透明度");
    separator();
    item(Rescue,L"移到当前屏幕中央并恢复拖动");
    item(Hide,IsWindowVisible(w) ? L"隐藏倒计时" : L"显示倒计时",false,trayReady);
    item(Quit,L"退出");
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(w);
    int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_RIGHTALIGN,
                           p.x,p.y,0,w,nullptr);
    PostMessageW(w,WM_NULL,0,0);
    DestroyMenu(m);
    switch (cmd) {
        case Edit: editTarget(w); return;
        case Top: cfg.top=!cfg.top; break;
        case Task: cfg.task=!cfg.task; break;
        case Caption: cfg.caption=!cfg.caption; break;
        case Background: cfg.background=!cfg.background; break;
        case BgColor: if (!chooseColor(w,cfg.bg)) return; break;
        case DigitColor: if (!chooseColor(w,cfg.fg)) return; break;
        case ResetColors: cfg.bg=defaultBg; cfg.fg=defaultDigits; break;
        case Pass: cfg.pass=!cfg.pass; break;
        case Drag: cfg.drag=!cfg.drag; break;
        case Small: case Medium: case Large: cfg.size=cmd-Small; break;
        case Solid: case Soft: case Faint: cfg.alpha=cmd-Solid; break;
        case Rescue: cfg.pass=false; cfg.drag=true; break;
        case Hide: ShowWindow(w,IsWindowVisible(w) ? SW_HIDE : SW_SHOWNOACTIVATE); return;
        case Quit: DestroyWindow(w); return;
        default: return;
    }
    apply(w,cmd==Rescue);
    if (cmd==Rescue) { ShowWindow(w,SW_SHOW); SetForegroundWindow(w); }
    settings(true);
}

void addTray(HWND w) {
    trayReady=Shell_NotifyIconW(NIM_ADD,&tray)!=FALSE;
    if (trayReady) KillTimer(w,2);
    else {
        // Explorer 尚未就绪时保留能操作的窗口入口。
        cfg.pass=false; cfg.task=true;
        apply(w);
        ShowWindow(w,SW_SHOWNOACTIVATE);
        SetTimer(w,2,3000,nullptr);
    }
}

LRESULT CALLBACK windowProc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if (taskbarCreated && msg==taskbarCreated) { addTray(w); return 0; }
    switch (msg) {
        case trayMsg:
            if (lp==WM_RBUTTONUP) menu(w);
            if (lp==WM_LBUTTONDBLCLK && (IsWindowEnabled(w) || editor)) {
                if (editor) SetForegroundWindow(editor);
                else editTarget(w);
            }
            return 0;
        case WM_TIMER:
            if (wp==1) tick(w);
            if (wp==2) addTray(w);
            return 0;
        case WM_TIMECHANGE: tick(w); return 0;
        case WM_POWERBROADCAST:
            if (wp==PBT_APMRESUMEAUTOMATIC) tick(w);
            return TRUE;
        case WM_PAINT: paint(w); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONDOWN:
            if (cfg.drag && !cfg.pass) {
                POINT p; GetCursorPos(&p);
                SendMessageW(w,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(p.x,p.y));
            }
            return 0;
        case WM_EXITSIZEMOVE: {
            RECT r; GetWindowRect(w,&r);
            cfg.x=r.left; cfg.y=r.top;
            settings(true);
            return 0;
        }
        case WM_CONTEXTMENU: menu(w); return 0;
        case WM_DISPLAYCHANGE: apply(w); return 0;
        case WM_CLOSE:
            if (trayReady) ShowWindow(w,SW_HIDE);
            else DestroyWindow(w);
            return 0;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE,&tray);
            if (digits) DeleteObject(digits);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}

// 生成带透明边角的 32 位时钟图标。
HICON clockIcon() {
    BITMAPINFO bi{};
    auto& b=bi.bmiHeader;
    b.biSize=sizeof(b); b.biWidth=32; b.biHeight=-32; b.biPlanes=1; b.biBitCount=32;
    void* bits=nullptr;
    HBITMAP color=CreateDIBSection(nullptr,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    BYTE empty[128]{};
    HBITMAP mask=CreateBitmap(32,32,1,1,empty);
    HICON icon=nullptr;
    if (mask && color) {
        for (int i=0;i<1024;++i) {
            int x=i%32-16, y=i/32-16, r=x*x+y*y;
            bool hand=(x>=-1 && x<=1 && y>=-9 && y<=1) ||
                      (x>=0 && x<=7 && y>=x/2-1 && y<=x/2+1);
            static_cast<DWORD*>(bits)[i]=r>225 ? 0 : (r>144 || hand ? 0xff7eefd3 : 0xff131a26);
        }
        ICONINFO ii{TRUE,0,0,mask,color};
        icon=CreateIconIndirect(&ii);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int) {
    SetProcessDPIAware();
    HDC dc=GetDC(nullptr);
    dpi=GetDeviceCaps(dc,LOGPIXELSY);
    ReleaseDC(nullptr,dc);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    cfg.x=work.left+48; cfg.y=work.top+48;
    settings(false);
    HICON icon=clockIcon();
    WNDCLASSW wc{};
    wc.hInstance=instance; wc.lpfnWndProc=windowProc;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=icon ? icon : LoadIconW(nullptr,IDI_APPLICATION);
    wc.lpszClassName=L"DailyCountdown.Win32.Main";
    if (!RegisterClassW(&wc)) return 1;
    HWND w=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,title,WS_POPUP,
                           cfg.x,cfg.y,1,1,nullptr,nullptr,instance,nullptr);
    if (!w) return 2;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    tray.cbSize=sizeof(tray); tray.hWnd=w; tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    tray.hIcon=wc.hIcon; tray.uCallbackMessage=trayMsg;
    refreshTitle(w); tick(w); apply(w); addTray(w);
    ShowWindow(w,SW_SHOWNOACTIVATE);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (icon) DestroyIcon(icon);
    return int(msg.wParam);
}
#endif
