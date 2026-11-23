# Puts this PC's ESP-IDF v6.1 on the path for this PowerShell session, then idf.py works:
#     . .\scripts\idf_env.ps1
#     idf.py build
# ESP-IDF lives in C:\workspace\esp (shared with the Open Weapon Mount Computer). Its Python env is built for 3.11,
# so ESP-IDF's own Python goes first on the path: with the system's 3.12 first, export.ps1 looks for an env that
# does not exist. Another PC: set OM_IDF_ROOT to the folder holding frameworks\ and tools\.
$root = if ($env:OM_IDF_ROOT) { $env:OM_IDF_ROOT } else { 'C:\workspace\esp' }
$env:IDF_TOOLS_PATH = Join-Path $root 'tools'
$env:IDF_PATH = Join-Path $root 'frameworks\esp-idf-v6.1'
$env:IDF_PYTHON_ENV_PATH = Join-Path $env:IDF_TOOLS_PATH 'python_env\idf6.1_py3.11_env'
foreach ($need in @($env:IDF_PATH, $env:IDF_PYTHON_ENV_PATH)) {
    if (-not (Test-Path $need)) { throw "ESP-IDF v6.1 not found: $need" }
}
$py = Get-ChildItem (Join-Path $env:IDF_TOOLS_PATH 'idf-python') -Directory | Select-Object -First 1
$env:PATH = "$($py.FullName);$env:PATH"
. (Join-Path $env:IDF_PATH 'export.ps1') *> $null
if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) { throw 'export.ps1 did not put idf.py on the path' }
