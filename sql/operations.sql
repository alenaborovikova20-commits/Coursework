ALTER TABLE transactions ADD COLUMN IF NOT EXISTS points int, ADD COLUMN IF NOT EXISTS state text,
 ADD COLUMN IF NOT EXISTS mac bytea, ADD COLUMN IF NOT EXISTS version bigint NOT NULL DEFAULT 1;
CREATE INDEX IF NOT EXISTS review_idx ON reviews(txn_id,revision,review_id);
ALTER TABLE transactions ADD COLUMN IF NOT EXISTS rules int[];
DROP FUNCTION IF EXISTS public.score(bigint,bigint,bigint,bigint);

-- История до текущей операции. При одинаковом времени учитываем порядок ввода.
CREATE OR REPLACE FUNCTION public.risk_rules(acc bigint, money bigint, tm bigint, id bigint)
RETURNS int[] LANGUAGE sql AS $$
 SELECT ARRAY[
  CASE WHEN money>=10000000 THEN 60 ELSE 0 END,
  CASE WHEN count(*) FILTER (WHERE timestamp>=tm-600)>=2 THEN 45 ELSE 0 END,
  CASE WHEN count(*) FILTER (WHERE timestamp>=tm-3600 AND amount=money)>=2 THEN 25 ELSE 0 END,
  CASE WHEN count(*)>=5 AND money>=1000000 AND money>=5*avg(amount) THEN 35 ELSE 0 END,
  CASE WHEN money+coalesce(sum(amount) FILTER (WHERE timestamp>=tm-tm%86400),0)>=30000000 THEN 40 ELSE 0 END
 ]
 FROM transactions WHERE NOT archived AND account_id=acc
 AND timestamp BETWEEN tm-2592000 AND tm AND (timestamp,txn_id)<(tm,id)
$$;
CREATE OR REPLACE FUNCTION public.total_risk(parts int[]) RETURNS int LANGUAGE sql IMMUTABLE AS $$
 SELECT sum(p)::int FROM unnest(parts) p
$$;
-- При повторной установке не восстанавливаем подписи изменённых данных.
DROP TRIGGER IF EXISTS seal_row ON transactions;
DROP FUNCTION IF EXISTS public.seal();
-- Формат подписи операций сохраняется при обновлении.
CREATE OR REPLACE FUNCTION public.txn_mac(t transactions) RETURNS bytea LANGUAGE sql STABLE AS $$
 SELECT sign_data('txn',CASE WHEN t.rules IS NULL THEN to_jsonb(t)-'mac'-'rules' ELSE to_jsonb(t)-'mac' END)
$$;
ALTER TABLE transactions ALTER mac SET NOT NULL, ALTER points SET NOT NULL, ALTER state SET NOT NULL;

CREATE OR REPLACE FUNCTION public.history_mac(h transaction_history) RETURNS bytea LANGUAGE sql STABLE AS $$
 SELECT sign_data('history',jsonb_build_array(h.history_id,h.txn_id,h.login,h.reason,h.snapshot,extract(epoch FROM h.occurred)))
$$;
CREATE OR REPLACE FUNCTION public.review_mac(r reviews) RETURNS bytea LANGUAGE sql STABLE AS $$
 SELECT sign_data('review',jsonb_build_array(r.review_id,r.txn_id,r.revision,r.login,r.decision,r.reason,extract(epoch FROM r.occurred)))
$$;
-- Однократная миграция базы 1.3.6: у истории и решений не было отдельных HMAC.
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_attribute WHERE attrelid='public.transaction_history'::regclass AND attname='mac' AND NOT attisdropped) THEN
  ALTER TABLE transaction_history ADD COLUMN mac bytea;
  UPDATE transaction_history h SET mac=history_mac(h);
 END IF;
 IF NOT EXISTS(SELECT FROM pg_attribute WHERE attrelid='public.reviews'::regclass AND attname='mac' AND NOT attisdropped) THEN
  ALTER TABLE reviews ADD COLUMN mac bytea;
  UPDATE reviews r SET mac=review_mac(r);
 END IF;
END $$;
ALTER TABLE transaction_history ALTER mac SET NOT NULL;
ALTER TABLE reviews ALTER mac SET NOT NULL;

-- Подписание вызывается только из разрешённых функций API.
CREATE OR REPLACE FUNCTION public.sign_transaction(id bigint) RETURNS void LANGUAGE sql AS $$
 UPDATE transactions t SET mac=txn_mac(t) WHERE t.txn_id=id
$$;
CREATE OR REPLACE FUNCTION public.record_history(id bigint, who text, why text, doc jsonb) RETURNS void
LANGUAGE plpgsql AS $$
DECLARE k bigint;
BEGIN
 INSERT INTO transaction_history(txn_id,login,reason,snapshot,mac)
 VALUES(id,who,why,doc,''::bytea) RETURNING history_id INTO k;
 UPDATE transaction_history h SET mac=history_mac(h) WHERE h.history_id=k;
END $$;

CREATE OR REPLACE FUNCTION public.integrity_errors() RETURNS bigint LANGUAGE plpgsql STABLE AS $$
BEGIN
 PERFORM require_key();
 RETURN (SELECT count(*) FROM transactions t WHERE t.mac IS DISTINCT FROM txn_mac(t))+
 (SELECT count(*) FROM audit_log a WHERE a.mac IS DISTINCT FROM audit_mac(a))+
 (SELECT count(*) FROM transaction_history h WHERE h.mac IS DISTINCT FROM history_mac(h))+
 (SELECT count(*) FROM reviews r WHERE r.mac IS DISTINCT FROM review_mac(r));
END $$;
CREATE OR REPLACE FUNCTION api.verify() RETURNS bigint LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor(0);
 RETURN integrity_errors();
END $$;

CREATE OR REPLACE FUNCTION api.journal() RETURNS SETOF transactions LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN PERFORM actor(); RETURN QUERY SELECT * FROM transactions WHERE NOT archived ORDER BY timestamp,txn_id; END $$;
CREATE OR REPLACE FUNCTION api.save(acc bigint,money bigint,kind int,id bigint DEFAULT NULL,v bigint DEFAULT NULL,why text DEFAULT NULL)
RETURNS bigint LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(1); tm bigint; p int; parts int[]; old_row transactions;
BEGIN
 LOCK TABLE transactions IN SHARE ROW EXCLUSIVE MODE;
 IF id IS NULL THEN
  tm=floor(extract(epoch FROM clock_timestamp()));
  parts=risk_rules(acc,money,tm,9223372036854775807);
  p=total_risk(parts);
  INSERT INTO transactions(account_id,amount,timestamp,region,device_id,txn_type,status,rules,points,state,mac)
  VALUES(acc,money,tm,'-','-',kind,0,parts,p,CASE WHEN p>=45 THEN 'Ожидает проверки' ELSE 'Не требует проверки' END,''::bytea)
  RETURNING txn_id INTO id;
  PERFORM sign_transaction(id);
  PERFORM record_history(id,a,'Регистрация',(SELECT to_jsonb(t)-'mac'-'status' FROM transactions t WHERE t.txn_id=id));
  PERFORM note(a,'Добавлена операция');
 ELSE
  SELECT * INTO old_row FROM transactions WHERE txn_id=id AND version=v AND NOT archived;
  IF NOT FOUND THEN RAISE EXCEPTION 'Обновите журнал. Запись изменилась'; END IF;
  IF old_row.mac IS DISTINCT FROM txn_mac(old_row) THEN RAISE EXCEPTION 'Нарушена целостность операции'; END IF;
  PERFORM record_history(id,a,why,to_jsonb(old_row)-'mac'-'status');
  parts=risk_rules(acc,money,old_row.timestamp,id);
  UPDATE transactions SET account_id=acc,amount=money,txn_type=kind,revision=revision+1,version=version+1,
   rules=parts,points=total_risk(parts),state='Ожидает проверки' WHERE txn_id=id;
  PERFORM sign_transaction(id);
  PERFORM note(a,'Исправлена операция');
 END IF;
 RETURN id;
END $$;
CREATE OR REPLACE FUNCTION api.review(id bigint,d text,why text,v bigint) RETURNS int LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(2); rev int; k bigint;
BEGIN
 UPDATE transactions t SET state=d,version=version+1 WHERE t.txn_id=id AND version=v AND NOT archived
 AND t.mac IS NOT DISTINCT FROM txn_mac(t)
 AND state IN ('Ожидает проверки','На рассмотрении','Дополнительная проверка') RETURNING revision INTO rev;
 IF NOT FOUND THEN RAISE EXCEPTION 'Проверка уже завершена, запись изменилась или нарушена её целостность'; END IF;
 PERFORM sign_transaction(id);
 INSERT INTO reviews(txn_id,revision,login,decision,reason,mac) VALUES(id,rev,a,d,why,''::bytea) RETURNING review_id INTO k;
 UPDATE reviews r SET mac=review_mac(r) WHERE r.review_id=k;
 PERFORM note(a,'Операция - '||d);
 RETURN rev;
END $$;
CREATE OR REPLACE FUNCTION api.history(id bigint) RETURNS TABLE(t timestamptz,n text,e text,info text)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor();
 RETURN QUERY SELECT occurred,login,reason,
  concat('Счёт ',snapshot->>'account_id',', ',
         replace(replace(to_char((snapshot->>'amount')::numeric/100,'FM99,999,999,999,999,999,990.00'),',',' '),'.',','),' руб., ',
         (ARRAY['Покупка','Перевод','Снятие','Пополнение'])[(snapshot->>'txn_type')::int+1],
         ', ',snapshot->>'state') FROM transaction_history WHERE txn_id=id
 UNION ALL SELECT occurred,login,decision,reason FROM reviews WHERE txn_id=id ORDER BY 1;
END $$;
DROP FUNCTION IF EXISTS api.archive();
CREATE FUNCTION api.archive() RETURNS TABLE(id bigint,acc bigint,money bigint,v bigint,tm bigint,kind int)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN PERFORM actor(0); RETURN QUERY SELECT txn_id,account_id,amount,version,timestamp,txn_type::int FROM transactions WHERE archived ORDER BY timestamp DESC,txn_id DESC; END $$;
CREATE OR REPLACE FUNCTION api.move(id bigint,v bigint,b boolean) RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(0);
BEGIN
 UPDATE transactions t SET archived=b,version=version+1 WHERE t.txn_id=id AND version=v AND archived<>b
 AND t.mac IS NOT DISTINCT FROM txn_mac(t);
 IF NOT FOUND THEN RAISE EXCEPTION 'Запись изменилась или нарушена её целостность'; END IF;
 PERFORM sign_transaction(id);
 PERFORM note(a,CASE WHEN b THEN 'Архивирование' ELSE 'Восстановление' END);
END $$;
CREATE OR REPLACE FUNCTION api.export_data() RETURNS jsonb LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM note(actor(0),'Запрошен экспорт JSON');
 RETURN (SELECT coalesce(jsonb_agg(jsonb_build_object(
  'account',account_id,'amount',amount,'currency',currency,'timestamp',timestamp,
  'type',(ARRAY['Покупка','Перевод','Снятие','Пополнение'])[txn_type+1],
  'state',state,'points',points,'rules',rules
 ) ORDER BY timestamp,txn_id),'[]') FROM transactions t WHERE NOT archived);
END $$;
CREATE OR REPLACE FUNCTION api.stats(acc bigint) RETURNS TABLE(total bigint,amount_rub numeric,large bigint,high bigint,confirmed bigint)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor(2);
 RETURN QUERY SELECT count(*),round(coalesce(sum(amount),0)/100,2),count(*) FILTER(WHERE amount>=10000000),
 count(*) FILTER(WHERE points>=100),count(*) FILTER(WHERE state='Подозрение подтверждено')
 FROM transactions WHERE NOT archived AND (acc IS NULL OR account_id=acc);
END $$;
