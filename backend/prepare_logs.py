import pandas as pd
import glob, os, json
from datetime import datetime, timezone

# Put all *_2k.log_structured.csv files in a folder named data/.
# Run: pip install pandas && python prepare_logs.py
# The script preserves every log occurrence. Repeated message text is not removed,
# because two identical messages can be separate observations at different times.

SEVERITY_MAP = {
    'D':'DEBUG','DEBUG':'DEBUG','I':'INFO','INFO':'INFO','V':'VERBOSE','VERBOSE':'VERBOSE',
    'W':'WARNING','WARN':'WARNING','WARNING':'WARNING','E':'ERROR','ERROR':'ERROR',
    'NOTICE':'NOTICE','FATAL':'FATAL','SEVERE':'SEVERE','CRITICAL':'CRITICAL',
    'ALERT':'ALERT','EMERGENCY':'EMERGENCY'
}

def val(x):
    return None if pd.isna(x) else x

def parse_timestamp(source, row):
    try:
        if source in ('HPC','BGL','Thunderbird'):
            value = row.get('Time') if source == 'HPC' else row.get('Timestamp')
            if pd.notna(value):
                return datetime.fromtimestamp(float(value), tz=timezone.utc).replace(tzinfo=None)
        if source == 'Apache': return datetime.strptime(str(row['Time']), '%a %b %d %H:%M:%S %Y')
        if source == 'HDFS':
            date = str(int(float(row['Date']))).zfill(6)
            time = str(int(float(row['Time']))).zfill(6)
            return datetime.strptime(date + time, '%m%d%y%H%M%S')
        if source == 'Hadoop': return datetime.strptime(f"{row['Date']} {row['Time']}", '%Y-%m-%d %H:%M:%S,%f')
        if source == 'HealthApp': return datetime.strptime(str(row['Time']), '%Y%m%d-%H:%M:%S:%f')
        if source == 'OpenStack': return datetime.strptime(f"{row['Date']} {row['Time']}", '%Y-%m-%d %H:%M:%S.%f')
        if source == 'Windows': return datetime.strptime(f"{row['Date']} {row['Time']}", '%Y-%m-%d %H:%M:%S')
        if source == 'Zookeeper': return datetime.strptime(f"{row['Date']} {row['Time']}", '%Y-%m-%d %H:%M:%S,%f')
    except (ValueError, TypeError, OverflowError, OSError):
        pass
    # No year in several datasets; don't invent one. Original fields stay in raw_record.
    return None

def main():
    files = sorted(glob.glob(os.path.join('data', '*_2k.log_structured.csv')))
    if not files: raise FileNotFoundError('No matching CSV files found in data/')
    records = []
    for path in files:
        source = os.path.basename(path).replace('_2k.log_structured.csv', '')
        df = pd.read_csv(path, low_memory=False)
        print(f'{source}: {len(df)} rows')
        for _, row in df.iterrows():
            raw = {k: val(v) for k, v in row.to_dict().items()}
            level = raw.get('Level')
            level_raw = str(level).strip() if level is not None else None
            severity = SEVERITY_MAP.get(level_raw.upper()) if level_raw else None
            if source == 'Linux' and level_raw and level_raw.lower() == 'combo': severity = None
            timestamp = parse_timestamp(source, row)
            line_id = raw.get('LineId')
            records.append({
                'record_id': f"{source}:{int(line_id) if line_id is not None else len(records)+1}",
                'source_dataset': source, 'source_line_id': line_id,
                'event_timestamp': timestamp.isoformat(sep=' ', timespec='microseconds') if timestamp else None,
                'timestamp_is_complete': timestamp is not None,
                'severity_raw': level_raw, 'severity_category': severity,
                'component': raw.get('Component'), 'content': raw.get('Content'),
                'event_id': raw.get('EventId'), 'event_template': raw.get('EventTemplate'),
                'raw_record': json.dumps(raw, ensure_ascii=False, default=str, separators=(',',':'))
            })
    result = pd.DataFrame(records)
    result.to_csv('combined_logs.csv', index=False)
    print(f"Saved {len(result)} rows to combined_logs.csv")
    print('Complete timestamps:', int(result['timestamp_is_complete'].sum()))
    print('Rows with known severity category:', int(result['severity_category'].notna().sum()))

if __name__ == '__main__': main()
