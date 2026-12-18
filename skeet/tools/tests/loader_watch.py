from pathlib import Path
root = Path(__file__).resolve().parents[2]
def read(p): return (root / p).read_text()

main = read('injector/main.cpp')

# Every launch path must keep the loader on the game after a successful
# inject: definition plus wrapper, manual and normal launch call sites.
assert main.count('watch_injected_game(') == 4, 'watcher must cover all three launch paths'
assert 'WaitForSingleObject(pi.hProcess, 40000)' not in main, \
    'the fixed 40s wait was replaced by the watcher'
# A failed injection keeps its message on screen instead of closing at once.
assert main.count('Sleep(4000)') >= 2

# The exit verdict classifies real crash codes, not just a raw number.
assert 'GetExitCodeProcess' in main and 'report_game_exit' in main
for code in ('0xC0000005ul', '0xC00000FDul', '0xC0000142ul', '0xC0000409ul',
             '0xE06D7363ul'):
    assert code in main, f'missing crash classification {code}'

# DLL health comes from the exported SkeetGetStatus, probed in-process.
assert '"SkeetGetStatus"' in main and 'IMAGE_DIRECTORY_ENTRY_EXPORT' in main
assert main.count('CreateRemoteThread') >= 2  # inject + status probe

# The startup reason is persisted beside the DLL before the status flips so
# the watcher can read it, and a successful start clears the stale report.
dll = read('src/client/source_dll.cpp')
assert 'skeet-error.log' in dll
failure = dll.split('void publish_failure(const char* reason) noexcept {', 1)[1]
failure = failure.split('\n}', 1)[0]
assert failure.index('write_startup_error_log(reason)') < \
       failure.index('status.store(SourceDllStatus::initialization_failed'), \
    'publish_failure must write the log before the status flip'
worker = dll.split('DWORD WINAPI initialize_source_application', 1)[1]
assert worker.index('status.store(SourceDllStatus::ready') < \
       worker.index('clear_startup_error_log()'), \
    'a successful start must clear the stale error log'

print('Loader watches the game after inject: status probe, crash verdict, persisted init errors')
