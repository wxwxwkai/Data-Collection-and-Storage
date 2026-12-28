-- 仅用于单次 AIR-06 独立测试库，按原始序号复算各段，避免用接收时间定位缺口。
PRAGMA integrity_check;
PRAGMA foreign_key_check;
SELECT s.status,s.origin,s.input_mode,c.sampling_rate_hz AS hz,
 (SELECT count(*) FROM raw_samples) AS raw_count,
 (SELECT count(*) FROM processed_samples) AS filtered_count,
 (SELECT count(*) FROM acquisition_gaps) AS saved_gaps,
 (SELECT count(*) FROM alerts) AS alerts,
 (SELECT count(*) FROM alert_acks) AS acks
 FROM sessions s JOIN config_snapshots c ON s.config_snapshot_id=c.id;
WITH ordered AS (
 SELECT source_seq AS seq,lag(source_seq) OVER(ORDER BY id) AS prev FROM raw_samples
) SELECT prev+1 AS missing_from,seq-1 AS missing_to FROM ordered WHERE seq<>prev+1;
SELECT count(*) AS results,count(heart_rate_bpm) AS valid,
 round(avg(heart_rate_bpm),3) AS mean_bpm,
 sum(result_status='INVALID' AND heart_rate_bpm IS NOT NULL) AS invalid_with_value
 FROM processed_results;
WITH windows AS (
 SELECT l.source_seq AS first,r.source_seq AS last,c.sampling_rate_hz AS hz,
 p.heart_rate_bpm AS bpm,a.id AS alert_id
 FROM processed_results p JOIN raw_samples l ON l.id=p.window_start_sample_id
 JOIN raw_samples r ON r.id=p.window_end_sample_id
 JOIN config_snapshots c ON c.id=p.config_snapshot_id
 LEFT JOIN alerts a ON a.result_id=p.id
), segments AS (
 SELECT *,CASE
 WHEN first>=20*hz AND last<40*hz THEN '恒值'
 WHEN first>=40*hz AND last<60*hz THEN '全零'
 WHEN first>=60*hz AND last<80*hz THEN '满量程'
 WHEN first<=100*hz AND last>100*hz THEN '跨漏采'
 WHEN first<140*hz AND last>=144*hz THEN '跨断流'
 WHEN first>=144*hz THEN '重连后'
 WHEN first>100*hz AND last<140*hz THEN '漏采后'
 WHEN last<20*hz THEN '初始对照'
 ELSE '其余含过渡' END AS segment FROM windows
) SELECT segment,count(*) AS total,count(bpm) AS valid,count(alert_id) AS alerts,
 min(CASE WHEN bpm IS NOT NULL THEN last END) AS first_valid_end FROM segments GROUP BY segment;
SELECT format,status FROM export_records;
