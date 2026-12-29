# Server integration and review policy

## Ownership

Create one instance per policy at startup. The library copies the prompt, compiles the vocabulary and starts one FIFO worker. The host owns model selection, process lifetime, routing and rate limits. Setting the port selects a local listener. Model weights, loading, CPU thread counts and GPU placement stay outside the API. Temperature and token budget affect sampling. Capacity and deadline protect the host.

A prompt is trusted configuration. Never accept it from players. To change voices, create another instance and drain the old one. Creation verifies settings without connecting. A missing model will therefore first be visible when a message needs review. Monitor result reasons.

## Message flow

1. Authenticate and authorize the sender, parse commands and resolve recipients before submitting chat. Apply per-sender quotas. Pass only the message body. Check the wire length before narrowing to a 32-bit size.
2. Assign an ID unique across all outstanding work on the instance. Reserve its routing record before submission when polling from a separate thread. Include the session generation, channel and original recipients.
3. For immediate pass, deliver the unchanged bytes. On rejection, withhold the message and tell the sender about the failure. Only a deferred decision produces a later result. An optional local echo can show the sender their original line.
4. Poll during normal server updates. Deferred outcomes can be pass, replacement or rejection. Discard stale sessions, honor blocks and recheck permissions. Never widen the original audience. Clean messages may overtake queued ones. A per-sender sequence number can help explain late arrivals.
5. Treat the returned bytes as untrusted display text. Escape them for the destination and never dispatch commands from generated output. Keep private chat out of shared logs. Account for the inference service's own logging policy.
6. Stop all callers before release. Drain outstanding IDs first if delivery matters. Release drops queued work and waits for the active job, which can take up to its remaining timeout plus scheduling delays.

The worker holds no queue lock during HTTP. Every admitted ID reserves a result slot until polled. Duplicate outstanding IDs are invalid. A full queue rejects new suspect messages immediately. Clean submissions still pass. A deadline covers queue residence and every edit in one message. Completion is observed when the worker reaches the job and the host polls, so a deadline is not a callback timer.

## Recognition

The detector retains original UTF-8 byte ranges while building a separate comparison stream. It folds case and compatibility characters, strips combining marks and default ignorables, and maps selected symbols, digits and Cyrillic lookalikes. It checks whole tokens first, then embedded words, repeated letters, separators and finally a bounded one-edit comparison including adjacent swaps. Short three-letter entries require boundaries. Common game words are exempt from approximate matching in the default vocabulary.

The initial vocabulary is intentionally small and English-oriented. Supply up to 256 whitespace-separated lowercase ASCII words encoded as hex (3–32 letters each, up to 17,000 configuration bytes total). For example, `746f776572` makes “tower” the only term. This replaces the default dictionary and disables its exceptions. Test changes against real benign chat. False positives and missed evasions are possible. This is a language filter, not a general harassment detector.

## Two editing scopes

A trusted first line of `@rewrite` opts into a whole-message edit. The worker sends one JSON-quoted message, including any flagged words, with the host instructions in the system role. It requests the entire replacement in a single edit field. With ambiguous-only input it can accept KEEP. A definite hit rules out KEEP. A candidate must be printable, clean on rescan and within 512 bytes. The original message is never returned as a fallback on model failure. No automatic retries or canned text are used.

The example runner uses 96 tokens, temperature 0.65 and a 60-second deadline so that a slow local CPU has room to finish. The public defaults remain unchanged. Protect the original packet separately from the generated delivery. The library cannot infer who actually took a tower, or whether an instruction about a mine is still correct. Use span mode for channels in which exact instructions matter. Review generated lines before enabling broad deployment.

## Generation and limits

For the default span mode, the model sees one message at a time, with the selected interval masked. For ambiguous matches it also receives the original candidate and may answer KEEP. Exact normalized matches cannot be accepted that way. Other words in the message can still be visible to the model. For multiple spans, each request uses the original context. The library alone splices the approved edits. A failure discards the whole result.

| Resource | Limit or policy |
| --- | --- |
| Message | 1–512 UTF-8 bytes, no control characters or line separators |
| Comparison | Up to 1,024 folded letters and eight spans. Up to 64 positions per repeated-letter match before consuming trailing repeats |
| Response | HTTP 200, at most 32 KiB, completed choice, single JSON edit field |
| Individual span edit | At most 160 bytes, checked again by the detector, no angle brackets or slash |
| Final payload | At most 512 bytes plus one terminating zero |
| Default mailbox | 32 outstanding IDs including unread results |
| Default deadline | 10 seconds across the entire message |

The detector checks spelling, not truth or grammar. A model can misunderstand a joke, follow hostile text or choose an inappropriate phrase. In span mode, only bytes outside the selected intervals are guaranteed unchanged. An embedded match can select a whole token. Treat loopback as a trusted local deployment boundary and keep the model endpoint private.

## Verification

The offline fixture exercises both sides of the protocol, including unavailable service, oversized HTTP bodies, invalid JSON, extra keys, echoed terms, incomplete generation, timeouts and a command-shaped reply. The C++ checks also exercise concurrent producers, duplicate IDs, capacity recovery, corrupted UTF-8 and output growth. Run the live comparison separately to assess style. Do not use golden sentences as correctness tests for stochastic inference.
