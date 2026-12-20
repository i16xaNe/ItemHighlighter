param([string]$Image, [string]$Output)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class ItemArt {
    public static void Pack(string path, string output) {
        using (var file = new StreamWriter(output)) {
            WriteRows(file, path, 1320);
            WriteRows(file, Path.Combine(Path.GetDirectoryName(path), "uniques.png"), 1472);
        }
    }
    private static void WriteRows(StreamWriter file, string path, int height) {
        using (var b = new Bitmap(path)) {
            if (b.Width != 1600 || b.Height != height) throw new InvalidDataException("Unexpected atlas size");
            var bits = b.LockBits(new Rectangle(0,0,b.Width,b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            var row = new int[b.Width];
            for (int y=0; y<b.Height; ++y) {
                Marshal.Copy(IntPtr.Add(bits.Scan0, y*bits.Stride), row, 0, row.Length);
                foreach(int value in row) {
                    if (value==0) file.Write("0,");
                    else { file.Write("0x"); file.Write(value.ToString("X8")); file.Write("u,"); }
                }
                file.WriteLine();
            }
            b.UnlockBits(bits);
        }
    }
}
'@ -ReferencedAssemblies System.Drawing
[ItemArt]::Pack($Image, $Output)
