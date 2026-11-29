# Public historical source data

The four `.txt` files are exact Project Ivalice sources from public commit
`9b165cf06fdcf632ae46c84fd368cfd197a202c2`, without added headers or newline
conversion. They contain project-owned runtime support, no recovered game code.
They are hash-checked data, never compiled or executed by this workflow.

`tools/exmem_source_bindings.py` pins their original SHA-256 values separately
from the reviewed current sources. The retained original identity must match
those literal pins. Current source is not evidence of old native execution.
Narrow repository LF attributes preserve exact source bytes on both platforms.
