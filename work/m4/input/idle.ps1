# Prints seconds since the last keyboard/mouse input in this desktop session (agent check before a cursor test:
# the pad-cursor test moves the real Windows cursor while the game window is in front).
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class UTSIdle {
  [StructLayout(LayoutKind.Sequential)] struct LII { public uint cbSize; public uint dwTime; }
  [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LII p);
  public static uint Seconds() { LII l = new LII(); l.cbSize = 8; GetLastInputInfo(ref l); return ((uint)Environment.TickCount - l.dwTime) / 1000; }
}
'@
[UTSIdle]::Seconds()
