> **Note:** Historical dataset preparation notes (including legacy MySQL import notes). The active database integration uses PostgreSQL/Supabase (`backend/src/db.cpp`, `backend/src/e3_query.cpp`); see the root [README.md](../README.md) for current setup and environment configuration.

# Unified Log Dataset (15 CSV sources)

## Files
- `combined_logs_30000.csv`: unified 30,000-row dataset.
- `prepare_logs.py`: preprocessing script to regenerate a unified CSV from source files in `data/`.
- `schema.sql`: MySQL database/table definition and example filtering queries.

## Important data decisions
- Each source row is preserved as a log occurrence; repeated message text is not automatically removed because it can represent a distinct event at a different time. `record_id` is unique by source and original `LineId`.
- The 15 input files contain 2,000 rows each, so there are 30,000 source rows total. If you deduplicate repeated messages by content, the count will fall below 30,000.
- `event_timestamp` is populated only when a full date/year or Unix timestamp is available. Several sources only have month/day and time, so the year is not guessed; those records have `event_timestamp` NULL while their original fields remain in `raw_record`.
- `severity_raw` preserves the source's level value. `severity_category` maps common values (e.g. `WARN` to `WARNING`, `E` to `ERROR`). Sources without a severity field remain NULL. Linux's `combo` is a format label, not a severity.
- `raw_record` preserves each source row's original columns as JSON so source-specific features are not lost.

## Rebuild the CSV
1. Create a `data/` folder.
2. Place all 15 original `*_2k.log_structured.csv` files inside `data/`.
3. Install dependencies: `pip install pandas`.
4. Run: `python prepare_logs.py`.

## Import to MySQL with phpMyAdmin
1. Open phpMyAdmin and run `schema.sql` using the SQL tab.
2. Select database `log_analytics` and table `logs`.
3. Use Import and select `combined_logs_30000.csv`. Choose CSV format and map columns in the file to the table columns in the same order.
4. If your phpMyAdmin version has trouble importing JSON columns from CSV, use the included Python script to load rows into MySQL or import the CSV into a staging table first.

## Example filters
```sql
SELECT record_id, source_dataset, event_timestamp, severity_category, content
FROM logs
WHERE severity_category = 'ERROR';

SELECT record_id, source_dataset, event_timestamp, severity_category, content
FROM logs
WHERE event_timestamp >= '2016-01-01 00:00:00'
  AND event_timestamp < '2017-01-01 00:00:00';
```
