Add-Type -AssemblyName System.Drawing
$icons = foreach ($side in 16,20,24,32,40,48,64,128,256) {
    $bmp = [System.Drawing.Bitmap]::new($side,$side)
    $gr = [System.Drawing.Graphics]::FromImage($bmp)
    $gr.SmoothingMode = 'AntiAlias'
    $gr.ScaleTransform($side/100.0,$side/100.0)
    function Add-IconPlane($color,$coords) {
        $pts = for ($i=0;$i -lt $coords.Count;$i+=2) { [Drawing.PointF]::new($coords[$i],$coords[$i+1]) }
        $brush = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($color))
        $gr.FillPolygon($brush,[Drawing.PointF[]]$pts)
        $brush.Dispose()
    }
    Add-IconPlane '#86D8FF' @(1,40,58,5,74,71,20,95)
    Add-IconPlane '#122E72' @(17,14,99,31,78,88,11,65)
    Add-IconPlane '#2563E8' @(19,11,98,28,77,82,13,61)
    Add-IconPlane '#F4FFFF' @(25,21,87,34,84,43,24,29)
    $memory = [System.IO.MemoryStream]::new()
    $bmp.Save($memory,[Drawing.Imaging.ImageFormat]::Png)
    $gr.Dispose()
    $bmp.Dispose()
    [PSCustomObject]@{ size=$side; data=$memory.ToArray() }
    $memory.Dispose()
}
$file = [IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\..\src\ui\SpinAny.ico"))
foreach ($value in @(0,1,$icons.Count)) { $file.Write([uint16]$value) }
$off=6+$icons.Count*16
foreach ($entry in $icons) {
    $size=[byte]($entry.size%256)
    $file.Write($size)
    $file.Write($size)
    foreach ($value in @(0,1,32)) { $file.Write([uint16]$value) }
    $file.Write([int]$entry.data.Length)
    $file.Write([int]$off)
    $off += $entry.data.Length
}
foreach ($entry in $icons) { $file.Write($entry.data) }
$file.Close()
