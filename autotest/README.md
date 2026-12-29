# ghostwriter Unit Tests

*ghostwriter* unit tests are written using the Qt Test library.  Please see instructions below for building and running.

## Prerequisites

Before the unit tests can be built and run, you must install the following on your operating system:

* cmake (version 3.16 or later)
* Qt 6.5 or later
* KDE Frameworks 6 (Extra CMake Modules, Sonnet, and KSyntaxHighlighting)
* Qt modules (see main README.md in root directory for Qt module dependencies)

## Building and running

Build the application with `-DBUILD_TESTING=ON`, as described in the main README.md.  Then run all tests from the build directory:

    > ctest --test-dir build

To run with verbose output of each assertion check, add the `-V` parameter:

    > ctest --test-dir build -V
