param([string]$Directory, [string]$Output)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$writer = [IO.StreamWriter]::new($Output)
try {
    $entries = foreach ($file in (Get-ChildItem -LiteralPath $Directory -File -Recurse -Filter '*.png' | Sort-Object Name)) {
        $name = $file.BaseName
        $bitmap = [Drawing.Bitmap]::new($file.FullName)
        try {
            $writer.WriteLine("static constexpr uint32_t ${name}Pixels[] = {")
            for ($y = 0; $y -lt $bitmap.Height; ++$y) {
                $row = for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                    '0x{0:X8}u' -f $bitmap.GetPixel($x, $y).ToArgb()
                }
                $writer.WriteLine(($row -join ',') + ',')
            }
            $writer.WriteLine('};')
            '{"' + $name + '", ' + $bitmap.Width + ', ' + $bitmap.Height + ', ' + $name + 'Pixels},'
        } finally {
            $bitmap.Dispose()
        }
    }
    $writer.WriteLine('static constexpr IconImage mechanicImages[] = {')
    foreach ($entry in $entries) { $writer.WriteLine($entry) }
    $writer.WriteLine('};')
} finally {
    $writer.Dispose()
}
