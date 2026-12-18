"""Failure-analysis pipeline over finished trial folders (see docs/eval-map.md).

Phase 2 adds ingestion: python -m harness.analysis ingest SRC... --out DIR
"""
from .ingest import INGEST_VERSION, SCHEMA_VERSION, ingest

__all__ = ["INGEST_VERSION", "SCHEMA_VERSION", "ingest"]
