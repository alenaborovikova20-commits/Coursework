-- Снимок данных. Права и аудит не откатываются вместе с операциями.
CREATE OR REPLACE FUNCTION public.snapshot_data() RETURNS jsonb LANGUAGE sql SET timezone='UTC' AS $$
 SELECT jsonb_build_object('format',2,
 'operations',coalesce((SELECT jsonb_agg(t ORDER BY txn_id) FROM transactions t),'[]'),
 'history',coalesce((SELECT jsonb_agg(h ORDER BY history_id) FROM transaction_history h),'[]'),
 'reviews',coalesce((SELECT jsonb_agg(r ORDER BY review_id) FROM reviews r),'[]'))
$$;
CREATE OR REPLACE FUNCTION api.backup() RETURNS jsonb LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE doc jsonb;
BEGIN
 PERFORM note(actor(0),'Запрошена резервная копия');
 LOCK TABLE transactions,transaction_history,reviews IN SHARE MODE;
 IF api.verify()<>0 THEN RAISE EXCEPTION 'Ошибка проверки целостности'; END IF;
 doc=snapshot_data();
 RETURN jsonb_build_object('data',doc,'mac',encode(sign_data('copy',doc),'hex'));
END $$;
CREATE OR REPLACE FUNCTION api.restore(pack jsonb,previous text) RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(0); doc jsonb=pack->'data';
BEGIN
 IF doc IS NULL OR doc->>'format' IS DISTINCT FROM '2' OR
 pack->>'mac' IS DISTINCT FROM encode(sign_data('copy',doc),'hex') THEN RAISE EXCEPTION 'Копия не принадлежит этой базе или повреждена'; END IF;
 LOCK TABLE transactions,transaction_history,reviews IN ACCESS EXCLUSIVE MODE;
 IF previous IS DISTINCT FROM encode(sign_data('copy',snapshot_data()),'hex') THEN RAISE EXCEPTION 'Данные изменились. Повторите восстановление'; END IF;
 DELETE FROM reviews;
 DELETE FROM transaction_history;
 DELETE FROM transactions;
 INSERT INTO transactions OVERRIDING SYSTEM VALUE SELECT * FROM jsonb_populate_recordset(NULL::transactions,doc->'operations');
 -- Общая подпись копии уже проверена. Старые JSON-снимки 1.3.6 не содержали MAC истории и решений.
 INSERT INTO transaction_history(history_id,txn_id,login,reason,snapshot,occurred,mac) OVERRIDING SYSTEM VALUE
 SELECT h.history_id,h.txn_id,h.login,h.reason,h.snapshot,h.occurred,coalesce(h.mac,history_mac(h))
 FROM jsonb_populate_recordset(NULL::transaction_history,doc->'history') h;
 INSERT INTO reviews(review_id,txn_id,revision,login,decision,reason,occurred,mac) OVERRIDING SYSTEM VALUE
 SELECT r.review_id,r.txn_id,r.revision,r.login,r.decision,r.reason,r.occurred,coalesce(r.mac,review_mac(r))
 FROM jsonb_populate_recordset(NULL::reviews,doc->'reviews') r;
 IF integrity_errors()<>0 THEN RAISE EXCEPTION 'Нарушена целостность восстановленных данных'; END IF;
 DELETE FROM sessions;
 PERFORM note(a,'Восстановлены операции и история из копии');
END $$;

CREATE INDEX IF NOT EXISTS history_txn_idx ON transaction_history(txn_id,history_id);
