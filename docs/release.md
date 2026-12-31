# Release review

1. Verify public attribution and licensing, supported game build, repository owner, tag, executable names, extension requirements, exact tool pins, notices and player instructions. Review code as text before compiling. Exclude credentials, settings, saves, game data, private diagnostics, capture paths, tools, SDK archives and build outputs from the source. Preserve LF in native sources and export definitions. Test the extracted source archive independently.
2. Build in a new path and record the exact revision, source inventory, compiler report and SDK inputs. Review x86 PE reports, mitigations, exports, loader dependencies, shipping defaults and controller suggestions. Check the four binary digests and the 15 members. The checksum within the ZIP covers the other 14 files. The external JSON covers all 15. Verify detached SHA-256 against a trusted record. Checksums establish identity. They do not certify safety.
3. Freeze that ZIP before the packaged test. On the intended Windows machine keep the system, browser and antivirus protections enabled. Use a normal non-elevated account. Check that the test directory is outside security exclusions. With the maintainer's consent scan only the exact ZIP and its fresh extraction using existing protection. Record SHA-256, protection engine and definitions, time, target, scan completion and results privately. Check [Microsoft's event reference](https://learn.microsoft.com/en-us/defender-endpoint/troubleshoot-microsoft-defender-antivirus) for matching scan start and finish IDs. Review detections for this folder and interval, including first play and restart. Stop on any warning. Preserve quarantine and the precise message. Do not ask players to bypass protections or upload logs or binaries.
4. Use a clean profile, verify the original inventory before and after, and follow the player guide. Check first startup, title recenter, menus, movement, objectives, tools, reading, focus transitions, audio, pause, dashboard, exit and continuation. Test both critical control families and controller switching at rest. Verify retained progress after maintenance. Cover both reference and lower recommendations on actual systems when possible. Record active profiles, driver versions, build, transport and physical results separately.
5. After approval only, publish the reviewed files without rebuilding. Verify downloads from the public release signed out. Compare the archive, checksum, JSON, exact extracted members and source tag with the approved evidence. Check the public README links and instructions. Retain a known working rollback version and evidence. If a warning appears, pause distribution of that file and investigate. Never silently replace an asset.

## Public build provenance

For v1.0.0 record the exact public commit and the SHA-256 of source.sha256
alongside the release tag. Publish the original EidolonVR-1.0.0-Windows.zip,
its .zip.sha256 and .zip.json sidecars from the same build. The JSON carries
the compiler identity, input recipe, configuration, source inventory hash,
archive hash and sizes and hashes for each member. The launchers are x64
.NET Framework programs. The native DLLs target x86 UCRT. The player is
unsigned. Keep clean source separate from tool archives and local reports.

Check the public tag and its source against the recorded revision. Download
the three assets as a visitor and verify against the approved hashes. Test
the links to the installation and build guides. Open new issues through
https://github.com/smurren/EidolonVR/issues without attaching private logs.