# <img src="./resources/icons/sc-apps-ghostwriter.svg" align="left" width="32" style="padding-right:5px"> ghostwriter

*ghostwriter* is a Windows text editor for Markdown, which is a plain text markup format created by John Gruber. For more information about Markdown, please visit John Gruber’s website at <http://www.daringfireball.net>.  *ghostwriter* provides a relaxing, distraction-free writing environment, whether your masterpiece be that next blog post, your school paper, or your NaNoWriMo novel.  For a tour of its features, please visit the [*ghostwriter* project site](https://ghostwriter.kde.org).

## Screenshots

You can view screenshots of the application at [*ghostwriter's* project site](https://ghostwriter.kde.org).

## Documentation

A quick reference guide is available [here](https://ghostwriter.kde.org/documentation/).

## Installation

*ghostwriter* runs on 64-bit Windows 10 (version 1809 or later) and Windows 11.  Other operating systems are not supported by this version of the source code.

Build the application from source as described below.

## Build

You will need the following:

* Visual Studio with the "Desktop development with C++" workload.  MinGW is not supported, since Qt WebEngine is not available for it.
* CMake 3.16 or later, and Ninja
* Qt 6.5 or later, including Qt SVG, Qt WebChannel, and Qt WebEngine
* Extra CMake Modules and KDE Frameworks 6 (ColorScheme, ConfigWidgets, CoreAddons, Sonnet, SyntaxHighlighting, WidgetsAddons, and XmlGui)

The simplest way to get Qt and KDE Frameworks is with [KDE Craft](https://community.kde.org/Craft), which provides prebuilt packages of both.

Open the *x64 Native Tools Command Prompt for VS*, and enter the following commands, where `C:\CraftRoot` is the location of your Qt and KDE Frameworks installation:

    > cd <your_ghostwriter_folder_location>
    > cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/CraftRoot -DCMAKE_INSTALL_PREFIX=C:/ghostwriter
    > cmake --build build
    > cmake --install build

To run the application, the `bin` folder of your Qt and KDE Frameworks installation must be in your `PATH`.  See the [unit test documentation](autotest/README.md) for how to build and run the tests.

### Known issue in full screen mode

Qt WebEngine may cause the entire window to be rendered with OpenGL.  This can trigger a bug in Windows in full screen mode where menus are no longer displayed.  If this affects you, disable GPU acceleration as described below.

## Command Line Usage

For terminal users, *ghostwriter* can be run from the command line.  In your terminal window, simply type the following:

    $ ghostwriter myfile.md

where `myfile.md` is the path to your Markdown text file.

An option to disable GPU acceleration `--disable-gpu` is also available.  Simply type the following:

    $ ghostwriter --disable-gpu

Use `--reading-mode` to start directly in HTML preview mode:

    $ ghostwriter --reading-mode myfile.md

A scenario where you may consider using software rendering would be if running the application in full screen mode on Windows.  See the known issue in the build instructions above for further details.  Note that the application may inconsistently launch on Windows with GPU acceleration disabled, and it may take several attempts before you can start it successfully.

## Additional Markdown Processors

*ghostwriter* has built-in support for the cmark-gfm processor.  However, it also can auto-detect Pandoc, MultiMarkdown, or cmark processors.  To use any or all of the latter three, simply install them and ensure that their installation locations are added to your system's `PATH` environment variable.  *ghostwriter* will auto-detect their installation on startup, and give you live HTML preview and export options accordingly.

## Contribute

Please read the [contributing guide](https://ghostwriter.kde.org/contribute/) on how to contribute.  Your help would be greatly appreciated!

## Licensing

The source code for *ghostwriter* is licensed under the [GNU General Public License Version 3](http://www.gnu.org/licenses/gpl.html).  However, various icons and third-party FOSS code (i.e., cmark-gfm, MathJax, etc.) have different licenses compatible with GPLv3.  Please read the COPYING or LICENSE files in the respective folders for the different licenses.
