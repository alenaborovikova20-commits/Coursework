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
 INSERT INTO transaction_history OVERRIDING SYSTEM VALUE SELECT * FROM jsonb_populate_recordset(NULL::transaction_history,doc->'history');
 INSERT INTO reviews OVERRIDING SYSTEM VALUE SELECT * FROM jsonb_populate_recordset(NULL::reviews,doc->'reviews');
 DELETE FROM sessions;
 PERFORM note(a,'Восстановлены операции и история из копии');
END $$;
