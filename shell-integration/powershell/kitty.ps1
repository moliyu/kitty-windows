# kitty shell integration for PowerShell (pwsh / Windows PowerShell)
# Emits OSC 7 (CWD reporting) and OSC 133 (prompt / command lifecycle markers)
if ($Global:__KITTY_SHELL_INTEGRATION_LOADED) { return }
$Global:__KITTY_SHELL_INTEGRATION_LOADED = $true

# Use UTF-8 (CP65001) for ConPTY and PowerShell pipes so UTF-8 CLI tools
# (git, rg, node, python, etc.) do not produce GBK/OEM mojibake.
try {
    $__kitty_utf8 = [System.Text.UTF8Encoding]::new($false)
    [Console]::InputEncoding = $__kitty_utf8
    [Console]::OutputEncoding = $__kitty_utf8
    $Global:OutputEncoding = $__kitty_utf8
} catch {}

$Global:__kitty_orig_prompt = $function:prompt
$Global:__kitty_last_cmd_ran = $false

function Global:prompt {
    $lastSuccess = $?
    $lastExit = if ($null -ne $LASTEXITCODE) { $LASTEXITCODE } elseif ($lastSuccess) { 0 } else { 1 }
    $esc = [char]27
    $bel = [char]7

    $out = ''
    if ($Global:__kitty_last_cmd_ran) {
        $out += "${esc}]133;D;${lastExit}${bel}"
    }
    $Global:__kitty_last_cmd_ran = $true

    # Report CWD via OSC 7 and update window/tab title via OSC 2 (matching macOS/Linux kitty)
    try {
        $loc = $executionContext.SessionState.Path.CurrentLocation
        if ($loc.Provider.Name -eq 'FileSystem') {
            $fsPath = $loc.ProviderPath
            $p = $fsPath -replace '\\', '/'
            $encoded = [System.Uri]::EscapeUriString($p)
            $hostName = [System.Net.Dns]::GetHostName()
            $out += "${esc}]7;kitty-shell-cwd://${hostName}/${encoded}${bel}"

            $title = $fsPath
            if ($HOME -and $title.StartsWith($HOME, [System.StringComparison]::OrdinalIgnoreCase)) {
                $rest = $title.Substring($HOME.Length)
                if ($rest -eq '' -or $rest.StartsWith('\') -or $rest.StartsWith('/')) {
                    $title = '~' + ($rest -replace '\\', '/')
                }
            }
            $out += "${esc}]2;${title}${bel}"
        }
    } catch {}

    # Mark prompt start (OSC 133;A)
    $out += "${esc}]133;A;redraw=last-line${bel}"

    $promptText = if ($Global:__kitty_orig_prompt) {
        & $Global:__kitty_orig_prompt
    } else {
        "PS $($executionContext.SessionState.Path.CurrentLocation)> "
    }

    # Mark prompt end / command input start (OSC 133;B)
    return "${out}${promptText}${esc}]133;B${bel}"
}

if (Get-Module -ListAvailable PSReadLine) {
    try {
        $origAccept = (Get-PSReadLineKeyHandler -Bound | Where-Object { $_.Key -eq 'Enter' } | Select-Object -First 1)
        Set-PSReadLineKeyHandler -Key Enter -ScriptBlock {
            $esc = [char]27
            $bel = [char]7
            [Console]::Write("${esc}]133;C${bel}")
            [Microsoft.PowerShell.PSConsoleReadLine]::AcceptLine()
        }
    } catch {}
}
