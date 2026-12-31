using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Diagnostics;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
public static class ExProbe {
    public class Pose {
        public RECT Frame;
        public double moveX,moveY,scale=1,roll,yaw,pitch;
        public Pose(RECT r){Frame=r;}
        public double[] At(double x,double y) {
            double cx=(Frame.L+Frame.R)*0.5, cy=(Frame.T+Frame.B)*0.5;
            x=(x-cx)*scale; y=(y-cy)*scale;
            double f=1.25*scale*Math.Sqrt(Frame.W*Frame.W+Frame.H*Frame.H);
            double y2=Math.Cos(pitch)*y,z2=Math.Sin(pitch)*y;
            double x3=Math.Cos(yaw)*x+Math.Sin(yaw)*z2;
            double z3=-Math.Sin(yaw)*x+Math.Cos(yaw)*z2;
            double w=1+z3/f;
            return new double[] {cx+moveX+(Math.Cos(roll)*x3-Math.Sin(roll)*y2)/w,cy+moveY+(Math.Sin(roll)*x3+Math.Cos(roll)*y2)/w};
        }
        public POINT Pixel(double x,double y){var p=At(x+0.5,y+0.5);return new POINT((int)Math.Floor(p[0]),(int)Math.Floor(p[1]));}
        public RECT Bounds() {
            RECT r=new RECT();r.L=r.T=99999;r.R=r.B=-99999;
            foreach(int x in new int[]{Frame.L,Frame.R}) foreach(int y in new int[]{Frame.T,Frame.B}) {
                var p=At(x,y);
                r.L=Math.Min(r.L,(int)Math.Floor(p[0]));r.T=Math.Min(r.T,(int)Math.Floor(p[1]));
                r.R=Math.Max(r.R,(int)Math.Ceiling(p[0]));r.B=Math.Max(r.B,(int)Math.Ceiling(p[1]));
            }
            int l=GetSystemMetrics(76),t=GetSystemMetrics(77);
            r.L=Math.Max(r.L,l);r.T=Math.Max(r.T,t);
            r.R=Math.Min(r.R,l+GetSystemMetrics(78));r.B=Math.Min(r.B,t+GetSystemMetrics(79));return r;
        }
    }
    public static bool Similar(RECT a,RECT b,int eps) {
        return Math.Abs(a.L-b.L)<=eps && Math.Abs(a.R-b.R)<=eps && Math.Abs(a.T-b.T)<=eps && Math.Abs(a.B-b.B)<=eps;
    }
    public static int Yellow(RECT r) {
        var dc=GetDC(IntPtr.Zero); int hits=0;
        if(dc==IntPtr.Zero)throw new Exception("Cannot sample pixels");
        try { for(int j=1;j<=3;j++){
           int x=r.L+r.W*j/4,y=r.T+r.H*j/4;
           for(int k=-1;k<5;k++)foreach (uint c in new[]{GetPixel(dc,r.L+k,y),GetPixel(dc,r.R-1-k,y),GetPixel(dc,x,r.T+k),GetPixel(dc,x,r.B-1-k)}) {
            uint cr=c&255,cg=(c>>8)&255,cb=(c>>16)&255;
            if(cr>=165 && cg>=140 && cb<50 && cr>cg && cr-cg<60)hits++;
           }
        } } finally {ReleaseDC(IntPtr.Zero,dc);}
        return hits;
    }
    public sealed class Cover : IDisposable {
        readonly Thread thread;
        uint tid;
        public IntPtr Window { get; private set; }
        public IntPtr Anchor { get; private set; }

        public Cover(int x,int y,int width,int height) {
            var ready=new TaskCompletionSource<IntPtr>();
            thread=new Thread(()=>{
                tid=GetCurrentThreadId();
                SetThreadDpiAwarenessContext((IntPtr)(-4));
                var cls=new WNDCLASS {
                    proc=DefWindowProc, instance=GetModuleHandle(null), background=(IntPtr)6,
                    name="SpinAny.WheelFixture."+Guid.NewGuid().ToString("N"),
                };
                if(RegisterClass(ref cls)==0) { ready.SetResult(IntPtr.Zero); return; }
                var window=CreateWindowEx(0,cls.name,"SpinAny wheel fixture",0x00C00000,
                    x,y,width,height,IntPtr.Zero,IntPtr.Zero,cls.instance,IntPtr.Zero);
                var anchor=CreateWindowEx(0x80,cls.name,null,0x80000000,
                    x,y,0,0,IntPtr.Zero,IntPtr.Zero,cls.instance,IntPtr.Zero);
                try {
                    // Leave one hidden normal window above the cover so its Z
                    // order can be adjusted without activating or pinning Chrome.
                    if(window==IntPtr.Zero || anchor==IntPtr.Zero ||
                        !SetWindowPos(anchor,(IntPtr)(-1),0,0,0,0,0x13) ||
                        !SetWindowPos(anchor,(IntPtr)(-2),0,0,0,0,0x13) ||
                        !SetWindowPos(window,anchor,x,y,width,height,0x50) ||
                        GetWindow(window,3)!=anchor) {
                        ready.SetResult(IntPtr.Zero);
                        return;
                    }
                    Anchor=anchor;
                    ready.SetResult(window);
                    MSG msg;
                    while(GetMessage(out msg,IntPtr.Zero,0,0)>0)DispatchMessage(ref msg);
                } finally {
                    if(window!=IntPtr.Zero)DestroyWindow(window);
                    if(anchor!=IntPtr.Zero)DestroyWindow(anchor);
                    UnregisterClass(cls.name,cls.instance);
                    GC.KeepAlive(cls.proc);
                }
            });
            thread.IsBackground=true;
            thread.Start();
            Window=ready.Task.GetAwaiter().GetResult();
            if(Window==IntPtr.Zero)throw new Exception("Cannot create wheel cover fixture");
        }
        public void Dispose() {
            if(thread.IsAlive && (!PostThreadMessage(tid,0x12,IntPtr.Zero,IntPtr.Zero) || !thread.Join(3000)))
                throw new Exception("Cannot close wheel cover fixture");
        }
    }
    [StructLayout(LayoutKind.Sequential)] struct MSG { public IntPtr hwnd;public uint message;public IntPtr wp,lp;public uint time;public POINT point;public uint lPrivate; }
    delegate IntPtr WindowProc(IntPtr h,uint msg,IntPtr wp,IntPtr lp);
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct WNDCLASS {
        public uint style;
        public WindowProc proc;
        public int classExtra,windowExtra;
        public IntPtr instance,icon,cursor,background;
        public string menu,name;
    }
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr GetModuleHandle(string name);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern ushort RegisterClass(ref WNDCLASS cls);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool UnregisterClass(string cls,IntPtr module);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr DefWindowProc(IntPtr h,uint msg,IntPtr wp,IntPtr lp);
    [DllImport("user32")] public static extern IntPtr GetWindow(IntPtr h,uint cmd);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr CreateWindowEx(uint ex,string cls,string name,uint style,int x,int y,int width,int height,IntPtr parent,IntPtr menu,IntPtr module,IntPtr data);
    [DllImport("user32")] static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetMessage(out MSG m,IntPtr h,uint min,uint max);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr DispatchMessage(ref MSG m);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool PostThreadMessage(uint tid,uint msg,IntPtr wp,IntPtr lp);
    [DllImport("user32")] public static extern int GetWindowRgn(IntPtr h,IntPtr rgn);
    [DllImport("gdi32")] public static extern IntPtr CreateRectRgn(int x1,int y1,int x2,int y2);
    [DllImport("gdi32")] public static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32")] public static extern bool PtInRegion(IntPtr rgn,int x,int y);
    public static string Region(IntPtr win,int x,int y){
        var r=Rect(win);
        var region=CreateRectRgn(0,0,0,0);
        try {
            int result=GetWindowRgn(win,region);
            bool inside=result==0 ? x>=r.L && x<r.R && y>=r.T && y<r.B : PtInRegion(region,x-r.L,y-r.T);
            return String.Format("{0}/{1}",result,inside);
        }
        finally{DeleteObject(region);}
    }
    [DllImport("user32")] public static extern int GetSystemMetrics(int i);
    public static void MoveActual(int x,int y) {int l=GetSystemMetrics(76),t=GetSystemMetrics(77),w=GetSystemMetrics(78),h=GetSystemMetrics(79);var i=new INPUT();i.type=0;i.data.M.x=(int)Math.Ceiling((x-l)*65536.0/w);i.data.M.y=(int)Math.Ceiling((y-t)*65536.0/h);i.data.M.flags=0xC001;i.data.M.tag=(IntPtr)0x5350494e;Send(i);}

    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X,Y; public POINT(int x,int y){X=x;Y=y;} }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; public int W{get{return R-L;}} public int H{get{return B-T;}} public override string ToString(){return String.Format("{0},{1} {2}x{3}",L,T,W,H);} }
    [StructLayout(LayoutKind.Sequential)] struct INPUT { public uint type; public InputData data; }
    [StructLayout(LayoutKind.Explicit)] struct InputData { [FieldOffset(0)] public Mouse M; [FieldOffset(0)] public Key K; }
    [StructLayout(LayoutKind.Sequential)] struct Mouse {public int x,y; public uint data,flags,time; public IntPtr tag;}
    [StructLayout(LayoutKind.Sequential)] struct Key {public ushort vk,scan; public uint flags,time; public IntPtr tag;}
    [StructLayout(LayoutKind.Sequential)] public struct MONITORINFO {public int size; public RECT monitor,work; public uint flags;}
    public delegate bool Visitor(IntPtr hwnd, IntPtr lparam);
    [DllImport("user32")] public static extern bool EnumWindows(Visitor f,IntPtr p);
    [DllImport("user32")] public static extern bool EnumChildWindows(IntPtr h,Visitor f,IntPtr p);
    [DllImport("user32")] public static extern IntPtr GetAncestor(IntPtr h,uint which);
    [DllImport("user32")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32")] public static extern bool IsZoomed(IntPtr h);
    [DllImport("user32")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32")] public static extern bool GetWindowRect(IntPtr h,out RECT r);
    [DllImport("user32")] public static extern bool GetClientRect(IntPtr h,out RECT r);
    [DllImport("user32")] public static extern bool ClientToScreen(IntPtr h,ref POINT p);
    [DllImport("user32")] public static extern bool GetCursorPos(out POINT p);
    [DllImport("user32")] public static extern bool SetCursorPos(int x,int y);
    [DllImport("user32")] public static extern short GetAsyncKeyState(int key);
    [DllImport("user32")] public static extern IntPtr WindowFromPoint(POINT p);
    [DllImport("user32")] public static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
    [DllImport("user32")] public static extern bool ShowWindowAsync(IntPtr h,int how);
    [DllImport("user32")] public static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int w,int height,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h,StringBuilder b,int n);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h,StringBuilder b,int n);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h,uint msg,IntPtr wp,IntPtr lp,uint flags,uint ms,out IntPtr result);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern bool PostMessage(IntPtr h,uint msg,IntPtr wp,IntPtr lp);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr h,string key);
    [DllImport("user32",EntryPoint="GetWindowLongW")] public static extern int Style(IntPtr h,int i);
    [DllImport("user32")] public static extern bool GetLayeredWindowAttributes(IntPtr h,IntPtr color,out byte alpha,out uint flags);
    [DllImport("user32")] public static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)] public static extern bool GetMonitorInfo(IntPtr h,ref MONITORINFO r);
    [DllImport("user32",SetLastError=true)] static extern uint SendInput(uint n,INPUT[] input,int size);
    [DllImport("dwmapi")] public static extern int DwmGetWindowAttribute(IntPtr h,uint attribute,out RECT r,int size);
    [DllImport("user32")] public static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32")] public static extern int ReleaseDC(IntPtr h,IntPtr dc);
    [DllImport("gdi32")] public static extern uint GetPixel(IntPtr dc,int x,int y);
    public static string Title(IntPtr h){var t=new StringBuilder(512);GetWindowText(h,t,t.Capacity);return t.ToString();}
    public static string Class(IntPtr h){var t=new StringBuilder(256);GetClassName(h,t,t.Capacity);return t.ToString();}
    public static RECT Rect(IntPtr h){RECT r;if(!GetWindowRect(h,out r))throw new Exception("Missing window");return r;}
    public static RECT Client(IntPtr h){RECT r; GetClientRect(h,out r); var p=new POINT(0,0); ClientToScreen(h,ref p); r.L+=p.X;r.R+=p.X;r.T+=p.Y;r.B+=p.Y;return r;}
    public static RECT Frame(IntPtr h){RECT r;return DwmGetWindowAttribute(h,9,out r,16)==0 ? r : Rect(h);}
    public static IntPtr Pack(int a,int b){return new IntPtr((a&65535)|(b<<16));}
    public static uint Pid(IntPtr h){uint p;GetWindowThreadProcessId(h,out p);return p;}
    public static POINT Cursor(){POINT p;GetCursorPos(out p);return p;}
    public static IntPtr Hit(int x,int y){return WindowFromPoint(new POINT(x,y));}
    public static IntPtr RootHit(int x,int y){return GetAncestor(Hit(x,y),2);}
    public static int NC(IntPtr h,int x,int y){IntPtr result; if(SendMessageTimeout(h,0x84,IntPtr.Zero,Pack(x,y),3,120,out result)==IntPtr.Zero)return -999;return result.ToInt32();}
    public static IntPtr[] Top(){var a=new List<IntPtr>();EnumWindows((h,p)=>{a.Add(h);return true;},IntPtr.Zero);return a.ToArray();}
    public static IntPtr[] Children(IntPtr window){var a=new List<IntPtr>();EnumChildWindows(window,(h,p)=>{a.Add(h);return true;},IntPtr.Zero);return a.ToArray();}
    public static void KeyInput(ushort vk,bool up){ var i=new INPUT();i.type=1;i.data.K.vk=vk;i.data.K.flags=(up?2u:0u)|((vk==0xA5||vk==0x23)?1u:0u);i.data.K.tag=(IntPtr)0x5350494e;Send(i);}
    public static void MouseInput(uint flags,int data){var i=new INPUT();i.type=0;i.data.M.flags=flags;i.data.M.data=unchecked((uint)data);i.data.M.tag=(IntPtr)0x5350494e;Send(i);}
    static void Send(INPUT i){if(SendInput(1,new[]{i},Marshal.SizeOf(typeof(INPUT)))!=1)throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());}
    public static bool Down(int key){return GetAsyncKeyState(key)<0;}
    public static void Warp(int x,int y){ if(!SetCursorPos(x,y))throw new Exception("Cannot move to sample"); }
    public static string Opacity(IntPtr h){byte a;uint f;return GetLayeredWindowAttributes(h,IntPtr.Zero,out a,out f)?a+"/"+f:"none";}
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern IntPtr GetSubMenu(IntPtr menu,int index);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint item,uint flags);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr owner,IntPtr menu,uint index,out RECT rect);
    static IntPtr PopupMenu(IntPtr popup) {
        IntPtr menu;
        return SendMessageTimeout(popup,0x1e1,IntPtr.Zero,IntPtr.Zero,3,200,out menu)!=IntPtr.Zero ? menu : IntPtr.Zero;
    }
    static uint SubmenuState(IntPtr submenu,uint command) {
        return submenu==IntPtr.Zero ? uint.MaxValue : GetMenuState(submenu,command,0);
    }
    public static bool SubmenuChecked(IntPtr popup,uint command) {
        var menu=PopupMenu(popup);
        for (int i=0;i<GetMenuItemCount(menu);i++) {
            uint state=SubmenuState(GetSubMenu(menu,i),command);
            if (state!=uint.MaxValue) return (state&8)!=0;
        }
        return false;
    }
    public static POINT MenuPoint(IntPtr popup,uint command,bool submenu=false) {
        var menu=PopupMenu(popup);
        if (menu!=IntPtr.Zero) {
            for (int i=0;i<GetMenuItemCount(menu);i++) {
                RECT rect;
                if ((submenu ? SubmenuState(GetSubMenu(menu,i),command)!=uint.MaxValue :
                     GetMenuItemID(menu,i)==command) &&
                    GetMenuItemRect(IntPtr.Zero,menu,(uint)i,out rect))
                    return new POINT((rect.L+rect.R)/2,(rect.T+rect.B)/2);
            }
        }
        throw new Exception("Missing popup command "+command);
    }
}
