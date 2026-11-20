# NOTICE

This repository documents and implements interoperability research for a device owned by
the author. It intentionally excludes:

- NAND/flash dumps and full firmware images
- Vendor and bank binaries (MATS, MFPS/MRFID/MPOWER/MGPS/SQLITECE/MIMAGE DLLs, EBOOT, etc.)
- Proprietary skin images and fonts extracted from the device
- User/bank data, database exports and fingerprint templates
- Redistributable third-party toolchains (eVC4, Platform SDK, Ghidra, JDK)

Third-party components referenced but not included:

- **Rockbox hwemul** (GPLv2) — used as the recovery-mode payload host; obtain from the Rockbox project.
 - **hwemul** is a hardware emulator for i.MX233; build/usage instructions are in its own repository.
- **Python packages**: pyusb/libusb, hidapi — install from PyPI.

Names and trademarks (BP-500, MIAXIS, i.MX233, Windows CE, etc.) belong to their owners and are
used only descriptively.
