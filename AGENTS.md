# KeepItClean development

- Open a pull request against main for every change. Leave merging to the owner.
- Use C++17, the repository formatter, blank lines between functions and Doxygen contracts covering parameters, ownership, lifetime, threading and failure. Document fields and private helpers.
- Keep the public header in include/public. Implementation headers belong in include/private, implementation in source, build support in build and scripts in scripts.
- Keep application style in host-supplied prompts. Preserve the synchronous clean path and bounded asynchronous review. Keep word alternatives in host-supplied dictionaries. Never hardcode full replies in the library.
- Encode screening terms and offensive samples in hex. Keep decoded logs, build output and model files out of version control.
- Run the offline tests before submitting. For prompt or inference changes exercise all seven live profiles and report the model and any limitations.
