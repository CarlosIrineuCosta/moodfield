# LED ring test for the BCR2000. Turn a knob, let go, and watch its ring.
# The script learns the controller number from your movement, then sweeps the ring and
# returns it to your value. It sends Control Change messages only. It stores nothing.
param([int]$Seconds = 90, [string]$Port = 'BCR2000')
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.Collections.Concurrent;
using System.Runtime.InteropServices;
public static class BcrMidi {
    delegate void Callback(IntPtr handle, uint message, IntPtr instance, IntPtr data, IntPtr time);
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct Caps { public ushort mid, pid; public uint version; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string name; public uint a, b, c; }
    [DllImport("winmm.dll")] static extern uint midiInGetNumDevs();
    [DllImport("winmm.dll")] static extern uint midiOutGetNumDevs();
    [DllImport("winmm.dll", CharSet = CharSet.Unicode)] static extern uint midiInGetDevCapsW(UIntPtr id, out Caps caps, uint size);
    [DllImport("winmm.dll", CharSet = CharSet.Unicode)] static extern uint midiOutGetDevCapsW(UIntPtr id, out Caps caps, uint size);
    [DllImport("winmm.dll")] static extern uint midiInOpen(out IntPtr handle, uint id, Callback callback, IntPtr instance, uint flags);
    [DllImport("winmm.dll")] static extern uint midiInStart(IntPtr handle);
    [DllImport("winmm.dll")] static extern uint midiInReset(IntPtr handle);
    [DllImport("winmm.dll")] static extern uint midiInClose(IntPtr handle);
    [DllImport("winmm.dll")] static extern uint midiOutOpen(out IntPtr handle, uint id, IntPtr callback, IntPtr instance, uint flags);
    [DllImport("winmm.dll")] static extern uint midiOutShortMsg(IntPtr handle, uint message);
    [DllImport("winmm.dll")] static extern uint midiOutClose(IntPtr handle);
    static readonly Callback keep = (h, m, i, d, t) => { if (m == 0x3C3) Received.Enqueue((int) d.ToInt64()); };
    static IntPtr input, output;
    public static readonly ConcurrentQueue<int> Received = new ConcurrentQueue<int>();
    public static bool Open(string name) {
        uint size = (uint) Marshal.SizeOf(typeof(Caps)); Caps caps;
        for (uint i = 0; i < midiInGetNumDevs() && input == IntPtr.Zero; i++)
            if (midiInGetDevCapsW((UIntPtr) i, out caps, size) == 0 && caps.name.Contains(name)) midiInOpen(out input, i, keep, IntPtr.Zero, 0x30000);
        for (uint i = 0; i < midiOutGetNumDevs() && output == IntPtr.Zero; i++)
            if (midiOutGetDevCapsW((UIntPtr) i, out caps, size) == 0 && caps.name.Contains(name)) midiOutOpen(out output, i, IntPtr.Zero, IntPtr.Zero, 0);
        return input != IntPtr.Zero && output != IntPtr.Zero && midiInStart(input) == 0;
    }
    public static uint Send(int status, int number, int value) { return midiOutShortMsg(output, (uint) (status | number << 8 | value << 16)); }
    public static void Close() {
        if (input != IntPtr.Zero) { midiInReset(input); midiInClose(input); input = IntPtr.Zero; }
        if (output != IntPtr.Zero) { midiOutClose(output); output = IntPtr.Zero; }
    }
}
'@

if (-not [BcrMidi]::Open($Port)) { [BcrMidi]::Close(); throw "Cannot open the MIDI input and output of $Port" }
Write-Host "Turn one knob at a time, then let go. The test runs for $Seconds seconds."
$seen = @{}
$others = 0
$errors = 0
try {
    $end = (Get-Date).AddSeconds($Seconds)
    $pending = $null
    while ((Get-Date) -lt $end) {
        $data = 0
        while ([BcrMidi]::Received.TryDequeue([ref]$data)) {
            $status = $data -band 0xFF
            if (($status -band 0xF0) -eq 0xB0) {
                $pending = @{ Status = $status; Number = ($data -shr 8) -band 0x7F; Value = ($data -shr 16) -band 0x7F; Time = Get-Date }
            } elseif ($status -lt 0xF0) { $others++ }
        }
        if ($pending -and ((Get-Date) - $pending.Time).TotalMilliseconds -gt 600) {
            $name = "channel $(($pending.Status -band 0x0F) + 1), CC $($pending.Number)"
            Write-Host "$name, last value $($pending.Value). Sweeping its lights."
            foreach ($value in @(0..15 | ForEach-Object { [math]::Min(127, $_ * 9) }) + 127 + @(15..0 | ForEach-Object { $_ * 8 }) + $pending.Value) {
                if ([BcrMidi]::Send($pending.Status, $pending.Number, $value)) { $errors++ }
                Start-Sleep -Milliseconds 60
            }
            $seen[$name] = 1 + $seen[$name]
            $pending = $null
        }
        Start-Sleep -Milliseconds 10
    }
} finally { [BcrMidi]::Close() }
Write-Host "Controls seen: $($seen.Count). Send errors: $errors. Other messages: $others."
