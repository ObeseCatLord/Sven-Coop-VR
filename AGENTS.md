# Test isolation

Run automated game, graphics, and OpenXR tests through `scripts/run-isolated-test.sh`. Use its private Xvfb option when a display is needed. If isolation or the software renderer fails, stop that test. Keep GPU devices, host display sockets, and hardware graphics runtimes out of automated tests. Never fall back to the desktop, Gamescope on the host GPU, or a hardware ICD. The CTest suite uses CPU code and mocked graphics calls.

Let the test runner remove its scratch output after each run. Use `--keep-output` only when a log or capture needs inspection after exit. Keep the specific files needed and remove the remaining scratch directory. Clean up temporary builds and staged game copies after use.

Use the existing read-only Steam installation for the stock relay test. For Windows, pass the x86 binary depot with `--windows-depot` so the runner can stage both sets of files as symlinks. Keep Wine and Proton prefixes for automated tests inside their run's scratch directory.
