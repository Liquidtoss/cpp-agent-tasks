# Do not use this folder

The publish step that wrote it merged the trial uploads by copying them over
each other, so Sonnet's and Opus's same-numbered trials overwrote each other:
trials 01–02 are Opus, 03–10 are Sonnet, and files may be mixed within a trial.
Its SUMMARY.txt is wrong.

Use `20261217-104703-stage-1-sonnet-opus-10-run50029731304`, rebuilt from the
same run's 20 uploads with each model in its own folder (fix in main c870252).
