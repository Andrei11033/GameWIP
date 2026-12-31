# Linux Tracy profiler backend selection.

# ------------------------------------------------------------
# Linux desktop session
# ------------------------------------------------------------

function Get-GameWipLinuxTracyProjects
{
    return @(
        # Shared command-line tools.
        @{
            Name = 'capture'
            Source = 'capture'
            Outputs = @(@{ Target = 'tracy-capture'; File = 'tracy-capture' })
            CMakeArguments = @()
        }
        @{
            Name = 'csvexport'
            Source = 'csvexport'
            Outputs = @(@{ Target = 'tracy-csvexport'; File = 'tracy-csvexport' })
            CMakeArguments = @()
        }
        @{
            Name = 'import'
            Source = 'import'
            Outputs = @(
                @{ Target = 'tracy-import-chrome'; File = 'tracy-import-chrome' }
                @{ Target = 'tracy-import-fuchsia'; File = 'tracy-import-fuchsia' }
            )
            CMakeArguments = @()
        }
        @{
            Name = 'update'
            Source = 'update'
            Outputs = @(@{ Target = 'tracy-update'; File = 'tracy-update' })
            CMakeArguments = @()
        }

        # Native profiler variants.
        @{
            Name = 'profiler-wayland'
            Source = 'profiler'
            Outputs = @(@{ Target = 'tracy-profiler'; File = 'tracy-profiler-wayland' })
            CMakeArguments = @('-DLEGACY=OFF')
        }
        @{
            Name = 'profiler-x11'
            Source = 'profiler'
            Outputs = @(@{ Target = 'tracy-profiler'; File = 'tracy-profiler-x11' })
            CMakeArguments = @(
                '-DLEGACY=ON',
                '-DDOWNLOAD_GLFW=ON',
                '-DGLFW_BUILD_WAYLAND=OFF',
                '-DGLFW_BUILD_X11=ON'
            )
        }
    )
}

function Get-GameWipLinuxTracyExecutableSet
{
    foreach ($project in Get-GameWipLinuxTracyProjects)
    {
        foreach ($output in $project.Outputs)
        {
            $output.File
        }
    }
}

function Get-GameWipTracyProfilerBackend
{
    if (-not [string]::IsNullOrWhiteSpace([string]$env:WAYLAND_DISPLAY))
    {
        return 'wayland'
    }

    if (-not [string]::IsNullOrWhiteSpace([string]$env:DISPLAY))
    {
        return 'x11'
    }

    return ''
}
