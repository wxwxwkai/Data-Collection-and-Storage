"""Application-service layer — boundary only in step 2.

Planned responsibilities (later steps): session/configuration orchestration,
alarm triggering and acknowledgement, history queries and report export.
Transaction boundaries belong here; Qt widgets must not issue SQL directly.
"""

