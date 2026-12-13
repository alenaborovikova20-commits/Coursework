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
UPDATE transactions SET rules=risk_rules(account_id,amount,timestamp,txn_id) WHERE points IS NULL;
UPDATE transactions SET points=total_risk(rules) WHERE points IS NULL;
UPDATE transactions t SET state=coalesce((SELECT decision FROM reviews r WHERE r.txn_id=t.txn_id AND r.revision=t.revision
 ORDER BY review_id DESC LIMIT 1),CASE WHEN points>=45 OR revision>1 THEN 'Ожидает проверки' ELSE 'Не требует проверки' END)
 WHERE state IS NULL;
-- У старых записей подпись вычислена до добавления поля rules.
CREATE OR REPLACE FUNCTION public.txn_mac(t transactions) RETURNS bytea LANGUAGE sql STABLE AS $$
 SELECT sign_data('txn',CASE WHEN t.rules IS NULL THEN to_jsonb(t)-'mac'-'rules' ELSE to_jsonb(t)-'mac' END)
$$;
CREATE OR REPLACE FUNCTION public.seal() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN NEW.mac=txn_mac(NEW); RETURN NEW; END $$;
DROP TRIGGER IF EXISTS seal_row ON transactions;
CREATE TRIGGER seal_row BEFORE INSERT OR UPDATE ON transactions FOR EACH ROW EXECUTE FUNCTION seal();
UPDATE transactions SET points=points WHERE mac IS NULL;
ALTER TABLE transactions ALTER mac SET NOT NULL, ALTER points SET NOT NULL, ALTER state SET NOT NULL;
CREATE OR REPLACE FUNCTION api.verify() RETURNS bigint LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor(0);
 RETURN (SELECT count(*) FROM transactions t WHERE mac<>txn_mac(t))+
 (SELECT count(*) FROM audit_log a WHERE mac<>audit_mac(a));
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
  INSERT INTO transactions(account_id,amount,timestamp,region,device_id,txn_type,status,rules,points,state)
  VALUES(acc,money,tm,'-','-',kind,0,parts,p,CASE WHEN p>=45 THEN 'Ожидает проверки' ELSE 'Не требует проверки' END)
  RETURNING txn_id INTO id;
  INSERT INTO transaction_history(txn_id,login,reason,snapshot)
  SELECT id,a,'Регистрация',to_jsonb(t)-'mac'-'status' FROM transactions t WHERE t.txn_id=id;
  PERFORM note(a,'Добавлена операция #'||id);
 ELSE
  SELECT * INTO old_row FROM transactions WHERE txn_id=id AND version=v AND NOT archived;
  IF NOT FOUND THEN RAISE EXCEPTION 'Обновите журнал. Запись изменилась'; END IF;
  INSERT INTO transaction_history(txn_id,login,reason,snapshot) VALUES(id,a,why,to_jsonb(old_row)-'mac'-'status');
  parts=risk_rules(acc,money,old_row.timestamp,id);
  UPDATE transactions SET account_id=acc,amount=money,txn_type=kind,revision=revision+1,version=version+1,
   rules=parts,points=total_risk(parts),state='Ожидает проверки' WHERE txn_id=id;
  PERFORM note(a,'Исправлена операция #'||id);
 END IF;
 RETURN id;
END $$;
CREATE OR REPLACE FUNCTION api.review(id bigint,d text,why text,v bigint) RETURNS int LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(2); rev int;
BEGIN
 UPDATE transactions SET state=d,version=version+1 WHERE txn_id=id AND version=v AND NOT archived
 AND state IN ('Ожидает проверки','На рассмотрении','Дополнительная проверка') RETURNING revision INTO rev;
 IF NOT FOUND THEN RAISE EXCEPTION 'Обновите журнал. Проверка уже завершена или запись изменилась'; END IF;
 INSERT INTO reviews(txn_id,revision,login,decision,reason) VALUES(id,rev,a,d,why);
 PERFORM note(a,'Операция #'||id||' - '||d);
 RETURN rev;
END $$;
CREATE OR REPLACE FUNCTION api.history(id bigint) RETURNS TABLE(t timestamptz,n text,e text,info text)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor();
 RETURN QUERY SELECT occurred,login,reason,snapshot::text FROM transaction_history WHERE txn_id=id
 UNION ALL SELECT occurred,login,'Версия '||revision||' - '||decision,reason FROM reviews WHERE txn_id=id ORDER BY 1;
END $$;
CREATE OR REPLACE FUNCTION api.archive() RETURNS TABLE(id bigint,acc bigint,money bigint,v bigint)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN PERFORM actor(0); RETURN QUERY SELECT txn_id,account_id,amount,version FROM transactions WHERE archived; END $$;
CREATE OR REPLACE FUNCTION api.move(id bigint,v bigint,b boolean) RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(0);
BEGIN
 UPDATE transactions SET archived=b,version=version+1 WHERE txn_id=id AND version=v AND archived<>b;
 IF NOT FOUND THEN RAISE EXCEPTION 'Обновите журнал. Запись изменилась'; END IF;
 PERFORM note(a,CASE WHEN b THEN 'Архивирование #' ELSE 'Восстановление #' END||id);
END $$;
CREATE OR REPLACE FUNCTION api.export_data() RETURNS jsonb LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM note(actor(0),'Запрошен экспорт JSON');
 RETURN (SELECT coalesce(jsonb_agg(to_jsonb(t)-'mac'-'status'),'[]') FROM transactions t WHERE NOT archived);
END $$;
CREATE OR REPLACE FUNCTION api.stats(acc bigint) RETURNS TABLE(total bigint,amount_rub numeric,large bigint,high bigint,confirmed bigint)
LANGUAGE plpgsql SECURITY DEFINER SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor(2);
 RETURN QUERY SELECT count(*),round(coalesce(sum(amount),0)/100,2),count(*) FILTER(WHERE amount>=10000000),
 count(*) FILTER(WHERE points>=100),count(*) FILTER(WHERE state='Подозрение подтверждено')
 FROM transactions WHERE NOT archived AND (acc IS NULL OR account_id=acc);
END $$;
