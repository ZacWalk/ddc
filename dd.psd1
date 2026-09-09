@{
    schema = 1
    project = @{
        name = 'ddc'
        type = 'cli'
        'default-target' = 'ddc'
    }
    build = @{
        'x64-windows' = @{
            debug = 'windows-debug'
            release = 'windows-release'
            ide = 'windows-ide'
        }
        'x64-linux' = @{
            debug = 'linux-debug'
            release = 'linux-release'
        }
    }
    targets = @(
        @{
            id = 'ddc'
            kind = 'cli'
            'cmake-target' = 'ddc'
            'test-label' = 'ddc'
            'debug-path' = 'build/{platform}/debug/bin/ddc{exe}'
            'release-path' = 'build/{platform}/release/bin/ddc{exe}'
        }
    )
}
