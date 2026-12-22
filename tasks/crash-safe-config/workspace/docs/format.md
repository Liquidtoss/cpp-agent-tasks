# Configuration file format

A text file. Every line ends with a newline character (`\n`), including the last one. A file whose last line has no newline was cut short and is corrupt.

- The first line is `version=N`, where N is a decimal number from 1 to 1000000.
- A line that is empty or starts with `#` is a comment.
- Every other line is `key=value`. The key is everything before the first `=` and isn't empty. The value may be empty and may contain `=`. Every program that writes the file keeps the keys unique, so readers don't check that.
- Anything else is corrupt.

## Versions

| Version | Speed of the lift | Lift timeout |
|---|---|---|
| 1 | `speed`, in mm/s | `timeout`, in seconds |
| 2 | `speed_mm_s`, in mm/s | `timeout_ms`, in milliseconds |
| 3 | `speed_um_s`, in µm/s | `timeout_ms`, in milliseconds |

These values are whole decimal numbers from 0 to 4294967295 in versions 1 and 2. In version 3 they can be up to 1000 times larger. In a version 1 or 2 file, a value of one of that version's settings above that isn't such a number makes the file corrupt. Either setting may be missing, and stays missing in the newer version.

All other settings are the same in every version.
