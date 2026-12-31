# The start picture with the English name of the game: only the logo of the original English splash (Data\English\Install_Final.bmp
# of EnglishZH.big) is laid over our picture, with a soft edge.
param([string]$Picture, [string]$Splash, [string]$Out)
Add-Type -AssemblyName System.Drawing
$j=[Drawing.Image]::FromFile($Picture); $b=[Drawing.Image]::FromFile($Splash)
$big=New-Object Drawing.Bitmap $j.Width,$j.Height
$g=[Drawing.Graphics]::FromImage($big); $g.InterpolationMode='HighQualityBicubic'; $g.PixelOffsetMode='HighQuality'
$g.DrawImage($b,(New-Object Drawing.Rectangle 0,0,$j.Width,$j.Height)); $g.Dispose()
$o=New-Object Drawing.Bitmap $j.Width,$j.Height
$g=[Drawing.Graphics]::FromImage($o); $g.DrawImage($j,(New-Object Drawing.Rectangle 0,0,$j.Width,$j.Height))
$m=New-Object Drawing.Imaging.ColorMatrix; $a=New-Object Drawing.Imaging.ImageAttributes
for($k=16;$k -ge 0;$k-=2){ $m.Matrix33=1.0/(1+$k/2); if($k -gt 0){$m.Matrix33=0.3}; $a.SetColorMatrix($m)
 $r=New-Object Drawing.Rectangle (396-$k),(396-$k),(706+2*$k),(248+2*$k)
 $g.DrawImage($big,$r,$r.X,$r.Y,$r.Width,$r.Height,[Drawing.GraphicsUnit]::Pixel,$a) }
$g.Dispose()
$codec=[Drawing.Imaging.ImageCodecInfo]::GetImageEncoders()|?{$_.MimeType -eq 'image/jpeg'}
$p=New-Object Drawing.Imaging.EncoderParameters 1; $p.Param[0]=New-Object Drawing.Imaging.EncoderParameter ([Drawing.Imaging.Encoder]::Quality),([long]93)
$o.Save($Out,$codec,$p)
