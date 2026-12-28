# look.ps1 [out folder] [picture] : makes the backgrounds of the setup from look.html with Edge, one of the exact size for each scaling
# of Windows (the sizes are in the help of Inno Setup, WizardBackImageFile), with 256 colours. They hold a picture of the game, so
# they are not in git. No version and no text for reading in them: nmteg-look.iss writes that itself.
param([string]$Out = 'C:\zh64\ui\setuplook', [string]$Picture = 'C:\zh64\ui\out\tb.jpg')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore, WindowsBase
# fewer colours with error diffusion; a pixel whose colour is in the list stays exactly that colour
Add-Type -TypeDefinition @'
public static class Few {
	public static byte[] Colors(byte[] p, int w, int h, byte[] list) {
		var result = new byte[w * h]; var exact = new System.Collections.Generic.Dictionary<int, byte>(); int n = list.Length / 3;
		for (int i = n - 1; i >= 0; i--) exact[list[i * 3] | list[i * 3 + 1] << 8 | list[i * 3 + 2] << 16] = (byte)i;
		var now = new float[(w + 2) * 3]; var next = new float[(w + 2) * 3];
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				int at = (y * w + x) * 3, e = (x + 1) * 3; byte same;
				if (exact.TryGetValue(p[at] | p[at + 1] << 8 | p[at + 2] << 16, out same)) { result[y * w + x] = same; continue; }
				float a = p[at] + now[e], b = p[at + 1] + now[e + 1], c = p[at + 2] + now[e + 2]; float best = 1e9f; int k = 0;
				for (int i = 0; i < n; i++) { float u = a - list[i * 3], v = b - list[i * 3 + 1], t = c - list[i * 3 + 2], d = u * u + 2 * v * v + t * t; if (d < best) { best = d; k = i; } }
				result[y * w + x] = (byte)k;
				for (int j = 0; j < 3; j++) { float d = (j == 0 ? a : j == 1 ? b : c) - list[k * 3 + j]; now[e + 3 + j] += d * 7 / 16; next[e - 3 + j] += d * 3 / 16; next[e + j] += d * 5 / 16; next[e + 3 + j] += d / 16; }
			}
			var swap = now; now = next; next = swap; System.Array.Clear(next, 0, next.Length);
		}
		return result;
	}
}
'@
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$work = Join-Path $Out 'work'
New-Item -ItemType Directory -Force $work | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'look.html') $work; Copy-Item $Picture (Join-Path $work 'tb.jpg')
# these colours stay exactly as they are, the buttons drawn by the setup lie on them
$fixed = '#0a1119', '#0e1822', '#1d2c3a', '#ffb52e', '#dfe7ee', '#a9b8c6', '#2d3f50' | ForEach-Object { [Windows.Media.ColorConverter]::ConvertFromString($_) }
foreach ($size in '596x432', '796x576', '994x720', '1193x864', '1272x922', '1630x1148') {
	$w, $h = $size -split 'x'; $scale = ([double]$w / 596).ToString([Globalization.CultureInfo]::InvariantCulture)
	foreach ($page in 'h', 'p') {
		$png = Join-Path $work "$page-$w.png"; if (Test-Path $png) { Remove-Item $png }
		$url = 'file:///' + ($work -replace '\\', '/') + "/look.html#$page"
		Start-Process $edge -Wait -WindowStyle Hidden -ArgumentList '--headless=new', '--disable-gpu', '--no-first-run', '--hide-scrollbars', '--allow-file-access-from-files', "--user-data-dir=`"$work\edge`"", '--window-size=596,440', "--force-device-scale-factor=$scale", '--virtual-time-budget=3000', "--screenshot=`"$png`"", "`"$url`""
		for ($i = 0; $i -lt 40 -and -not (Test-Path $png); $i++) { Start-Sleep -Milliseconds 250 }
		Start-Sleep -Milliseconds 300
		$stream = [IO.File]::OpenRead($png); $full = [Windows.Media.Imaging.BitmapFrame]::Create($stream, 'PreservePixelFormat', 'OnLoad'); $stream.Close()
		$cut = New-Object Windows.Media.Imaging.CroppedBitmap $full, (New-Object Windows.Int32Rect 0, 0, $w, $h)
		$rgb = New-Object Windows.Media.Imaging.FormatConvertedBitmap $cut, ([Windows.Media.PixelFormats]::Bgr24), $null, 0
		$colors = New-Object 'Collections.Generic.List[Windows.Media.Color]'
		$fixed | ForEach-Object { $colors.Add($_) }
		(New-Object Windows.Media.Imaging.BitmapPalette $rgb, 248).Colors | ForEach-Object { if (-not $colors.Contains($_)) { $colors.Add($_) } }
		$all = New-Object byte[] ([int]$w * [int]$h * 3); $rgb.CopyPixels((New-Object Windows.Int32Rect 0, 0, $w, $h), $all, [int]$w * 3, 0)
		$list = New-Object byte[] ($colors.Count * 3); for ($i = 0; $i -lt $colors.Count; $i++) { $list[$i * 3] = $colors[$i].B; $list[$i * 3 + 1] = $colors[$i].G; $list[$i * 3 + 2] = $colors[$i].R }
		$few = [Few]::Colors($all, $w, $h, $list)
		$small = [Windows.Media.Imaging.BitmapSource]::Create($w, $h, 96, 96, [Windows.Media.PixelFormats]::Indexed8, [Windows.Media.Imaging.BitmapPalette]::new($colors), $few, [int]$w)
		$encoder = New-Object Windows.Media.Imaging.PngBitmapEncoder; $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($small))
		$file = [IO.File]::Create((Join-Path $Out "$page-$w.png")); $encoder.Save($file); $file.Close()
		"$page-$w.png $((Get-Item (Join-Path $Out "$page-$w.png")).Length) of $($full.PixelWidth)x$($full.PixelHeight)"
	}
}
