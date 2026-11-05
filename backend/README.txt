CSV EXPORT — EXACT ATTRIBUTES REQUESTED

SOURCE.csv
  source_dataset, source_line_id

EVENT.csv
  event_id, event_template, event_timestamp, timestamp_is_complete

SEVERITY.csv
  severity_category, severity_raw

LOG.csv
  record_id, content, raw_record, component, source_dataset, event_id,
  severity_category

RECORD_TERM.csv
  record_id, term

INDEX_TERM.csv
  term

All requested attributes are present. Blank values are preserved where the
source data does not provide a value; no missing severity or timestamp is
invented.

IMPORTANT RELATIONAL KEY NOTE:
These CSVs preserve the requested attributes exactly, but the diagram's
foreign-key design needs a small correction before enforcing constraints:
- SOURCE has repeated source_dataset values because source_line_id varies
  per log row. Therefore source_dataset alone is not a unique parent key
  in SOURCE.csv. To use source_dataset as LOG's FK, SOURCE needs one row
  per distinct source_dataset (and source_line_id should be stored in LOG).
- EVENT has repeated event_id values with different templates/timestamps.
  Therefore event_id alone is not unique in EVENT.csv and cannot be the
  referenced parent key for LOG.event_id without a surrogate/composite key
  or a revised relationship.
- SEVERITY has multiple severity_raw labels per severity_category. If
  LOG.severity_category references SEVERITY, severity_category must be
  unique there; otherwise use a composite relationship or a separate
  category lookup.
- RECORD_TERM has the requested composite key (record_id, term), and
  INDEX_TERM.term is unique.

These are data-model constraints, not missing CSV attributes.
