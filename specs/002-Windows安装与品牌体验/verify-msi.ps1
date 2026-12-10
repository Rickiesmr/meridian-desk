# R-020、R-021、R-023：在安装前检查实际 MSI 的品牌和桌面入口。
param([Parameter(Mandatory)][string]$Msi)

$ErrorActionPreference = 'Stop'
$package = (Resolve-Path -LiteralPath $Msi).Path
$installer = New-Object -ComObject WindowsInstaller.Installer
$database = $installer.GetType().InvokeMember('OpenDatabase', 'InvokeMethod', $null, $installer, @($package, 0))

function Read-MsiColumn([string]$Query) {
    $view = $database.GetType().InvokeMember('OpenView', 'InvokeMethod', $null, $database, @($Query))
    try {
        $null = $view.GetType().InvokeMember('Execute', 'InvokeMethod', $null, $view, $null)
        while ($row = $view.GetType().InvokeMember('Fetch', 'InvokeMethod', $null, $view, $null)) {
            $row.GetType().InvokeMember('StringData', 'GetProperty', $null, $row, @(1))
        }
    } finally {
        $null = $view.GetType().InvokeMember('Close', 'InvokeMethod', $null, $view, $null)
    }
}

$failures = @()
if ((Read-MsiColumn 'SELECT `Value` FROM `Property` WHERE `Property` = ''ProductName''') -cne 'Meridian Desk') {
    $failures += 'R-023: MSI ProductName must be Meridian Desk.'
}
if (-not (Read-MsiColumn 'SELECT `Shortcut` FROM `Shortcut` WHERE `Directory_` = ''DesktopFolder''')) {
    $failures += 'R-021: MSI is missing a desktop shortcut.'
}
$directory = Read-MsiColumn 'SELECT `DefaultDir` FROM `Directory` WHERE `Directory` = ''INSTALLFOLDER'''
# WiX may prefix the long directory name with its generated 8.3 alias.
if (($directory -split '\|')[-1] -cne 'Meridian Desk') {
    $failures += 'R-020: MSI is missing the Meridian Desk application directory.'
}
if ($failures) {
    $failures | Write-Output
    exit 1
}
Write-Output 'MSI metadata passed.'
