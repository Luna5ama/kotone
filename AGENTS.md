<!-- vela:worktrees -->
## Worktrees

Use the current checkout when it fits. When work needs isolation, inspect `vela-resource slot-pool` and `git worktree list` from the main checkout. Reuse an available numbered sibling (`kotone-N`, N is a positive integer). Confirm its branch, owner, local changes and active consumers before claiming it. When all suitable siblings are occupied, allocate the next available numbered sibling through the project slot allocator. Start or attach the chat in the returned existing directory. The chat launcher must select Local before opening the chat. Keep slot IDs distinct from directory numbers.
<!-- /vela:worktrees -->
