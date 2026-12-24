param(
  [Parameter(Mandatory=$true)][string]$Source,
  [Parameter(Mandatory=$true)][string]$Out,
  [Parameter(Mandatory=$false)][string]$TocNote = "(open in Word, right-click here, Update Field)"
)
$ErrorActionPreference = "Stop"

function Esc([string]$s) {
  return $s.Replace("&","&amp;").Replace("<","&lt;").Replace(">","&gt;")
}
function Run([string]$text, [string]$extra) {
  $rpr = '<w:rPr><w:rFonts w:ascii="Times New Roman" w:hAnsi="Times New Roman" w:cs="Times New Roman"/><w:sz w:val="28"/><w:szCs w:val="28"/>' + $extra + '</w:rPr>'
  return '<w:r>' + $rpr + '<w:t xml:space="preserve">' + (Esc $text) + '</w:t></w:r>'
}
function Para([string]$inner) { return '<w:p>' + $inner + '</w:p>' }
function PPr([string]$extra) { return '<w:pPr>' + $extra + '</w:pPr>' }
$NIND = '<w:spacing w:line="360" w:lineRule="auto"/><w:ind w:firstLine="0"/><w:jc w:val="center"/>'
$NINDJ = '<w:spacing w:line="360" w:lineRule="auto"/><w:ind w:firstLine="709"/><w:jc w:val="both"/>'

$lines = [System.IO.File]::ReadAllLines($Source, [System.Text.Encoding]::UTF8)
$body = New-Object System.Text.StringBuilder
$tblRows = New-Object System.Collections.Generic.List[string]
$lastPB = $false

function FlushTable {
  if ($script:tblRows.Count -eq 0) { return }
  [void]$script:body.Append('<w:tbl><w:tblPr><w:tblW w:w="0" w:type="auto"/><w:tblBorders><w:top w:val="single" w:sz="4" w:color="000000"/><w:left w:val="single" w:sz="4" w:color="000000"/><w:bottom w:val="single" w:sz="4" w:color="000000"/><w:right w:val="single" w:sz="4" w:color="000000"/><w:insideH w:val="single" w:sz="4" w:color="000000"/><w:insideV w:val="single" w:sz="4" w:color="000000"/></w:tblBorders></w:tblPr>')
  $first = $true
  foreach ($row in $script:tblRows) {
    $cells = $row.Split("|")
    [void]$script:body.Append('<w:tr>')
    foreach ($cell in $cells) {
      $bold = ""
      if ($first) { $bold = '<w:b/>' }
      $cellP = '<w:pPr><w:spacing w:line="240" w:lineRule="auto" w:before="40" w:after="40"/><w:ind w:firstLine="0"/><w:jc w:val="left"/></w:pPr>' + (Run $cell $bold)
      [void]$script:body.Append('<w:tc><w:tcPr><w:tcW w:w="0" w:type="auto"/></w:tcPr>' + (Para $cellP) + '</w:tc>')
    }
    [void]$script:body.Append('</w:tr>')
    $first = $false
  }
  [void]$script:body.Append('</w:tbl>')
  $script:tblRows.Clear()
  $script:lastPB = $false
}

foreach ($raw in $lines) {
  $line = $raw.TrimEnd()
  if ($line.Trim().Length -eq 0) { continue }

  if ($line.StartsWith('#TBL ')) {
    FlushTable
    $script:tblRows.Add($line.Substring(5))
    continue
  }
  if ($line.StartsWith('#R ')) {
    $script:tblRows.Add($line.Substring(3))
    continue
  }
  if ($line -eq '#PB') {
    FlushTable
    [void]$script:body.Append((Para '<w:r><w:br w:type="page"/></w:r>'))
    $script:lastPB = $true
    continue
  }
  if ($line -eq '#TOC') {
    FlushTable
    $toc = '<w:p><w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText xml:space="preserve"> TOC \o "1-2" \h \z \u </w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/></w:r>' + (Run $TocNote '<w:i/>') + '<w:r><w:fldChar w:fldCharType="end"/></w:r></w:p>'
    [void]$script:body.Append($toc)
    $script:lastPB = $false
    continue
  }
  if ($line.StartsWith('#H1 ')) {
    FlushTable
    $text = $line.Substring(4)
    $pbb = ''
    if (-not $script:lastPB) { $pbb = '<w:pageBreakBefore/>' }
    $jc = 'left'; $ind = '<w:ind w:firstLine="709"/>'
    if ($text -notmatch '^[0-9]') { $jc = 'center'; $ind = '' }
    $ppr = '<w:pStyle w:val="Heading1"/><w:spacing w:before="360" w:after="360" w:line="360" w:lineRule="auto"/>' + $pbb + '<w:jc w:val="' + $jc + '"/>' + $ind
    [void]$script:body.Append((Para ('<w:pPr>' + $ppr + '</w:pPr>' + (Run $text '<w:b/>'))))
    $script:lastPB = $false
    continue
  }
  if ($line.StartsWith('#H2 ')) {
    FlushTable
    $text = $line.Substring(4)
    $ppr = '<w:pStyle w:val="Heading2"/><w:spacing w:before="240" w:after="240" w:line="360" w:lineRule="auto"/><w:ind w:firstLine="709"/><w:jc w:val="left"/>'
    [void]$script:body.Append((Para ('<w:pPr>' + $ppr + '</w:pPr>' + (Run $text '<w:b/>'))))
    $script:lastPB = $false
    continue
  }
  if ($line.StartsWith('#CB ')) {
    FlushTable
    $p = Para ((PPr $NIND) + (Run $line.Substring(4) '<w:b/>'))
    [void]$script:body.Append($p)
    $script:lastPB = $false
    continue
  }
  if ($line.StartsWith('#C ')) {
    FlushTable
    $p = Para ((PPr $NIND) + (Run $line.Substring(3) ''))
    [void]$script:body.Append($p)
    $script:lastPB = $false
    continue
  }
  FlushTable
  $p = Para ((PPr $NINDJ) + (Run $line ''))
  [void]$script:body.Append($p)
  $script:lastPB = $false
}
FlushTable

$sect = '<w:sectPr><w:footerReference w:type="default" r:id="rId2"/><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1134" w:right="850" w:bottom="1134" w:left="1701" w:header="708" w:footer="708" w:gutter="0"/><w:titlePg/></w:sectPr>'
$document = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><w:body>' + $body.ToString() + $sect + '</w:body></w:document>'

$contentTypes = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/><Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/><Override PartName="/word/footer1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml"/></Types>'

$rels = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>'

$docRels = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer" Target="footer1.xml"/></Relationships>'

$footer = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:ftr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:p><w:pPr><w:jc w:val="center"/></w:pPr><w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText xml:space="preserve"> PAGE </w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/></w:r><w:r><w:t>2</w:t></w:r><w:r><w:fldChar w:fldCharType="end"/></w:r></w:p></w:ftr>'

$styles = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/><w:pPr><w:spacing w:line="360" w:lineRule="auto"/><w:jc w:val="both"/></w:pPr><w:rPr><w:rFonts w:ascii="Times New Roman" w:hAnsi="Times New Roman" w:cs="Times New Roman"/><w:sz w:val="28"/><w:szCs w:val="28"/></w:rPr></w:style><w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:basedOn w:val="Normal"/><w:next w:val="Normal"/><w:pPr><w:keepNext/><w:spacing w:before="360" w:after="360"/><w:outlineLvl w:val="0"/></w:pPr><w:rPr><w:b/><w:caps/></w:rPr></w:style><w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:basedOn w:val="Normal"/><w:next w:val="Normal"/><w:pPr><w:keepNext/><w:spacing w:before="240" w:after="240"/><w:outlineLvl w:val="1"/></w:pPr><w:rPr><w:b/></w:rPr></w:style></w:styles>'

$stage = Join-Path $env:TEMP "docx_staging"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Path "$stage\word\_rels", "$stage\_rels" | Out-Null
$enc = New-Object System.Text.UTF8Encoding($false)
[IO.File]::WriteAllText("$stage\[Content_Types].xml", $contentTypes, $enc)
[IO.File]::WriteAllText("$stage\_rels\.rels", $rels, $enc)
[IO.File]::WriteAllText("$stage\word\_rels\document.xml.rels", $docRels, $enc)
[IO.File]::WriteAllText("$stage\word\document.xml", $document, $enc)
[IO.File]::WriteAllText("$stage\word\styles.xml", $styles, $enc)
[IO.File]::WriteAllText("$stage\word\footer1.xml", $footer, $enc)

Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path $Out) { Remove-Item $Out -Force }
$zip = [IO.Compression.ZipFile]::Open($Out, "Create")
$files = Get-ChildItem $stage -Recurse -File | Sort-Object FullName
foreach ($f in $files) {
  $rel = $f.FullName.Substring($stage.Length + 1).Replace("\", "/").TrimStart("/")
  $entry = $zip.CreateEntry($rel)
  $es = $entry.Open()
  $bytes = [IO.File]::ReadAllBytes($f.FullName)
  $es.Write($bytes, 0, $bytes.Length)
  $es.Close()
}
$zip.Dispose()

Write-Output ("OK: " + $Out)
Write-Output ("XML size: " + $document.Length + " chars | source lines: " + $lines.Count)
