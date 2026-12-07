from pathlib import Path
root = Path(__file__).resolve().parents[2]
shot = (root / 'src/rage/shot_log.cpp').read_text()
assert 'no anim |' not in shot and 'yes anim |' not in shot
assert 'console_prefixed' not in shot
assert shot.count('if (!settings.detailed.value)') == 2
assert '#%d HIT' not in shot and '#%d%s' not in shot
feedback = (root / 'src/rage/shot_feedback.cpp').read_text()
assert 'log_jitter_result(' in feedback
assert 'log_jitter_fire(' in (root / 'src/rage/post_firing.cpp').read_text()
print('Shot status spam removed; resolver feedback retained')
