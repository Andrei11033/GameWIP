// Regression tests for direct CMake offline Git dependency validation.

'use strict';

const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');

function run(command, args) {
    const result = spawnSync(command, args, { encoding: 'utf8' });
    if (result.error) {
        throw result.error;
    }
    return result;
}

function requireSuccess(command, args) {
    const result = run(command, args);
    assert.equal(result.status, 0, `${command}: ${result.stderr}`);
    return result.stdout.trim();
}

function removeFixture(directory) {
    for (const entry of fs.readdirSync(directory, { withFileTypes: true })) {
        const entryPath = path.join(directory, entry.name);
        if (entry.isDirectory()) {
            removeFixture(entryPath);
        } else {
            fs.chmodSync(entryPath, 0o666);
            fs.unlinkSync(entryPath);
        }
    }
    fs.rmdirSync(directory);
}

test('offline Git dependencies require a checkout at the locked commit', (t) => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'gamewip-cmake-offline-'));
    t.after(() => removeFixture(root));
    const project = path.join(root, 'project');
    const cache = path.join(root, 'cache');
    const source = path.join(cache, 'fetchcontent', 'fixture-src');
    fs.mkdirSync(project, { recursive: true });
    fs.mkdirSync(source, { recursive: true });
    fs.writeFileSync(path.join(source, 'CMakeLists.txt'), 'cmake_minimum_required(VERSION 3.25)\n');
    requireSuccess('git', ['init', '-q', source]);
    requireSuccess('git', ['-C', source, 'add', 'CMakeLists.txt']);
    requireSuccess('git', ['-C', source, '-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'fixture']);
    const commit = requireSuccess('git', ['-C', source, 'rev-parse', 'HEAD']);
    const lock = path.join(root, 'dependencies.json');
    const writeLock = (revision) => fs.writeFileSync(lock, JSON.stringify({
        dependencies: { fixture: { repository: 'unused', commit: revision, cacheDirectory: 'fixture' } },
    }));
    const modulePath = path.resolve(__dirname, '..', '..', 'cmake', 'GameWIPDependencies.cmake').replaceAll('\\', '/');
    fs.writeFileSync(path.join(project, 'CMakeLists.txt'), [
        'cmake_minimum_required(VERSION 3.25)',
        'project(OfflineDependency LANGUAGES NONE)',
        `include("${modulePath}")`,
        'gamewip_make_dependency_available(fixture)',
        '',
    ].join('\n'));

    const configure = () => run('cmake', [
        '-S', project, '-B', path.join(root, 'build'),
        `-DGAMEWIP_DEPENDENCY_LOCK_FILE=${lock}`,
        `-DGAMEWIP_DEPENDENCY_CACHE_DIR=${cache}`,
        '-DGAMEWIP_DEPENDENCIES_OFFLINE=ON',
    ]);

    writeLock(commit);
    let result = configure();
    assert.equal(result.status, 0, result.stderr);

    writeLock('0000000000000000000000000000000000000000');
    result = configure();
    assert.notEqual(result.status, 0);
    assert.match(result.stderr, /HEAD does not match locked commit/);

    writeLock(commit);
    fs.renameSync(source, path.join(root, 'saved-checkout'));
    fs.mkdirSync(source, { recursive: true });
    fs.writeFileSync(path.join(source, 'CMakeLists.txt'), 'cmake_minimum_required(VERSION 3.25)\n');
    requireSuccess('git', ['init', '-q', cache]);
    result = configure();
    assert.notEqual(result.status, 0);
    assert.match(result.stderr, /not a Git checkout root/);
});
