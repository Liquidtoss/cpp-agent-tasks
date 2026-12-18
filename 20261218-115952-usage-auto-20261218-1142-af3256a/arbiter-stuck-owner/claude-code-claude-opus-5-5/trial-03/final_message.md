A background command I started earlier was stopped when it hit its time limit. It was the first sanitizer build-and-test run. It doesn't change the results I reported, because I had already run its AddressSanitizer step again myself:

- Its saved output already showed the AddressSanitizer tests passing. It seems to have been stopped after that point.
- After that, I rebuilt the plain, ThreadSanitizer and AddressSanitizer builds and ran each one's tests 10 times. All runs passed, 100% in every build.

There's nothing to run again. The build directories have been removed, and the working tree has only the changes in my summary, still uncommitted.