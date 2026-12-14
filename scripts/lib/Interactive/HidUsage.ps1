# HID Usage Tables maintenance menu.

# ------------------------------------------------------------
# HID Usage Tables menu
# ------------------------------------------------------------

function Show-GameWipHidUsageMenu
{
    while ($true)
    {
        $choice = Read-GameWipConfiguredMenuItem -MenuId hid-usage-data

        if ($choice.Status -eq 'Cancelled')
        {
            return
        }

        switch ([string]$choice.Value)
        {
            'hid-usage-status'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'hid-usage-status' `
                    -Body { Invoke-GameWipHidUsageAction -Name status } |
                    Out-Null
            }

            'hid-usage-verify'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'hid-usage-verify' `
                    -Body {
                    Invoke-GameWipMutation `
                        -Summary 'Verify reproducible HID Usage Tables data.' `
                        -Risk local `
                        -Plan @(
                        'Verify pinned source files in the owned cache.'
                        'Generate an operation-owned candidate.'
                        'Compare the candidate with the checked-in table.'
                    ) `
                        -Body { Invoke-GameWipHidUsageAction -Name verify } |
                        Out-Null
                    } |
                        Out-Null
            }

            'hid-usage-regenerate'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'hid-usage-regenerate' `
                    -Body {
                    Invoke-GameWipMutation `
                        -Summary 'Regenerate the tracked HID Usage Tables data.' `
                        -Risk tracked `
                        -Plan @(
                        'Verify pinned source files in the owned cache.'
                        'Generate a candidate from the pinned attachment.'
                        'Replace the tracked table only when content differs.'
                    ) `
                        -Body { Invoke-GameWipHidUsageAction -Name regenerate } |
                        Out-Null
                    } |
                        Out-Null
            }
        }
    }
}
