# Advanced project crash-dump management menu.

function Read-GameWipWindowsCrashDumpEntry
{
    $dumps = @(Get-GameWipWindowsCrashDumps)

    if ($dumps.Count -eq 0)
    {
        Write-Host 'No project .dmp files were found in the helper folder or the Windows LocalDumps folder.'
        return $null
    }

    $choices = [System.Collections.Generic.List[string]]::new()
    foreach ($index in 0..($dumps.Count - 1))
    {
        $dump = $dumps[$index]
        $choices.Add(('[{0}] {1} | {2:g} | {3}' -f ($index + 1), $dump.Name, $dump.Modified, $dump.Ownership)) | Out-Null
    }

    $choice = Read-GameWipNamedChoice -Prompt 'Dump' -Choices $choices.ToArray()
    if ($null -eq $choice)
    {
        return $null
    }

    $match = [string]$choice -match '^\[(?<index>\d+)\]'
    if (-not $match)
    {
        throw 'The selected crash dump entry is invalid.'
    }

    return $dumps[[int]$Matches.index - 1]
}

function Show-GameWipCrashDumpMenu
{
    while ($true)
    {
        $choice = Read-GameWipConfiguredMenuItem -MenuId crash-dumps

        if ($choice.Status -eq 'Cancelled')
        {
            return
        }

        switch ([string]$choice.Value)
        {
            'crash-dumps-status'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-status' `
                    -Body { Show-GameWipCrashDumpStatus } |
                    Out-Null
            }

            'crash-dumps-enable'
            {
                $risk = if (Test-GameWipWindowsHost)
                {
                    'machine'
                }
                else
                {
                    'local'
                }
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-enable' `
                    -Body {
                    Invoke-GameWipMutation `
                        -Summary 'Enable automatic crash dumps for GameWIP executables.' `
                        -Risk $risk `
                        -Plan @(
                        'Windows: request administrator approval to configure per-executable Windows Error Reporting LocalDumps settings.'
                        'Linux: persist an opt-in that raises the soft core limit for helper-launched project executables.'
                        'System-wide crash-dump and retention policy is not changed.'
                    ) `
                        -Body { Enable-GameWipCrashDumps } |
                        Out-Null
                    } |
                    Out-Null
            }

            'crash-dumps-disable'
            {
                $risk = if (Test-GameWipWindowsHost)
                {
                    'machine'
                }
                else
                {
                    'local'
                }
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-disable' `
                    -Body {
                    Invoke-GameWipMutation `
                        -Summary 'Disable the GameWIP helper crash-dump opt-in.' `
                        -Risk $risk `
                        -Plan @(
                        'Windows: restore per-executable WER values previously changed by this helper.'
                        'Linux: stop raising the soft core limit for helper-launched project executables.'
                        'Existing dumps and system-wide crash-dump policy remain untouched.'
                    ) `
                        -Body { Disable-GameWipCrashDumps } |
                        Out-Null
                    } |
                    Out-Null
            }

            'crash-dumps-list'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-list' `
                    -Body {
                    if (Test-GameWipWindowsHost)
                    {
                        $dumps = @(Show-GameWipCrashDumpList)
                        Write-GameWipSection 'Project crash dumps'
                        if ($dumps.Count -eq 0)
                        {
                            Write-Host 'No project .dmp files were found.'
                        }
                        else
                        {
                            foreach ($dump in $dumps)
                            {
                                Write-Host ('{0:g}  {1,10:N0} bytes  {2}  [{3}]' -f $dump.Modified, $dump.SizeBytes, $dump.Name, $dump.Ownership)
                                Write-Host "    $($dump.Path)"
                            }
                        }
                    }
                    else
                    {
                        Show-GameWipCrashDumpList | Out-Null
                    }
                } |
                    Out-Null
            }

            'crash-dumps-view'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-view' `
                    -Body {
                    if (Test-GameWipWindowsHost)
                    {
                        $dump = Read-GameWipWindowsCrashDumpEntry
                        if ($null -ne $dump)
                        {
                            Open-GameWipCrashDump -Dump $dump
                        }
                    }
                    else
                    {
                        $processId = Read-GameWipCrashDumpProcessId
                        if ($null -ne $processId)
                        {
                            Open-GameWipCrashDump -Dump ([pscustomobject]@{ ProcessId = $processId })
                        }
                    }
                } |
                    Out-Null
            }

            'crash-dumps-info'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-info' `
                    -Body {
                    if (Test-GameWipWindowsHost)
                    {
                        Write-Host 'Select View dump to open a Windows dump in WinDbg or its associated debugger.'
                    }
                    else
                    {
                        $processId = Read-GameWipCrashDumpProcessId
                        if ($null -ne $processId)
                        {
                            Invoke-GameWipCrashDumpInfo -ProcessId $processId
                        }
                    }
                } |
                    Out-Null
            }

            'crash-dumps-export'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-export' `
                    -Body {
                    if (Test-GameWipWindowsHost)
                    {
                        $dump = Read-GameWipWindowsCrashDumpEntry
                        if ($null -ne $dump)
                        {
                            Export-GameWipWindowsCrashDump -Dump $dump
                        }
                    }
                    else
                    {
                        $processId = Read-GameWipCrashDumpProcessId
                        if ($null -ne $processId)
                        {
                            Export-GameWipCrashDump -ProcessId $processId
                        }
                    }
                } |
                    Out-Null
            }

            'crash-dumps-clean'
            {
                $directory = Get-GameWipCrashDumpDirectory
                Invoke-GameWipInteractiveOperation `
                    -Label 'crash-dumps-clean' `
                    -Body {
                    Invoke-GameWipMutation `
                        -Summary 'Delete files inside the helper-owned crash-dump folder.' `
                        -Risk destructive `
                        -TypedPhrase 'CLEAN DUMPS' `
                        -Plan @(
                        "Remove files inside the marked helper-owned dump directory '$directory' while preserving its ownership marker."
                        'Do not delete Windows user crash dumps outside build/gamewip/crashdumps or systemd-managed Linux core files.'
                    ) `
                        -Body { Clear-GameWipCrashDumps } |
                        Out-Null
                    } |
                    Out-Null
            }
        }
    }
}
