CREATE TABLE IF NOT EXISTS public.secret(id boolean PRIMARY KEY CHECK(id), k bytea NOT NULL CHECK(octet_length(k)=32));
-- Ключ создаётся только для нового пустого экземпляра.
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM secret WHERE id) THEN
  IF EXISTS(SELECT FROM users) OR EXISTS(SELECT FROM transactions) OR EXISTS(SELECT FROM audit_log)
   OR EXISTS(SELECT FROM transaction_history) OR EXISTS(SELECT FROM reviews) THEN
   RAISE EXCEPTION 'Секретный ключ HMAC отсутствует';
  END IF;
  INSERT INTO secret VALUES(true,gen_random_bytes(32));
 END IF;
END $$;
CREATE TABLE IF NOT EXISTS public.sessions(pid int PRIMARY KEY, started timestamptz, uid bigint, seen timestamptz);
DELETE FROM sessions WHERE NOT EXISTS (SELECT FROM pg_stat_activity a WHERE a.pid=sessions.pid AND a.backend_start=sessions.started);

CREATE OR REPLACE FUNCTION public.require_key() RETURNS bytea
LANGUAGE plpgsql STABLE SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE key_data bytea;
BEGIN
 SELECT k INTO key_data FROM secret WHERE id;
 IF octet_length(key_data) IS DISTINCT FROM 32 THEN RAISE EXCEPTION 'Секретный ключ HMAC отсутствует или повреждён'; END IF;
 RETURN key_data;
END $$;
SELECT octet_length(require_key());
CREATE OR REPLACE FUNCTION public.sign_data(kind text, doc jsonb) RETURNS bytea
LANGUAGE sql STABLE SET search_path=pg_catalog,public,pg_temp AS $$
 SELECT hmac(convert_to(kind||doc::text,'UTF8'),require_key(),'sha256')
$$;
CREATE OR REPLACE FUNCTION public.audit_mac(a audit_log) RETURNS bytea
LANGUAGE sql STABLE AS $$
 SELECT sign_data('audit',jsonb_build_array(a.event_id,a.user_id,a.login,a.event,extract(epoch FROM a.occurred)))
$$;
DROP TRIGGER IF EXISTS immutable ON audit_log;
DROP TRIGGER IF EXISTS immutable_truncate ON audit_log;
-- Только первичное добавление столбца допускает вычисление подписей старых строк.
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_attribute WHERE attrelid='public.audit_log'::regclass AND attname='mac' AND NOT attisdropped) THEN
  ALTER TABLE audit_log ADD COLUMN mac bytea;
  UPDATE audit_log a SET mac=audit_mac(a);
 END IF;
END $$;
ALTER TABLE audit_log ALTER COLUMN mac SET NOT NULL;
CREATE OR REPLACE FUNCTION public.stamp() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
 RAISE EXCEPTION 'Аудит доступен только для добавления';
END $$;
CREATE TRIGGER immutable BEFORE DELETE OR UPDATE ON audit_log FOR EACH ROW EXECUTE FUNCTION stamp();
CREATE TRIGGER immutable_truncate BEFORE TRUNCATE ON audit_log FOR EACH STATEMENT EXECUTE FUNCTION stamp();
CREATE OR REPLACE FUNCTION public.note(who text, msg text) RETURNS void
LANGUAGE plpgsql SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE item audit_log;
BEGIN
 item.event_id=nextval(pg_get_serial_sequence('public.audit_log','event_id')::regclass);
 item.user_id=(SELECT user_id FROM users WHERE login=who);
 item.login=who;
 item.event=msg;
 item.occurred=now();
 item.mac=audit_mac(item);
 INSERT INTO audit_log(event_id,user_id,login,event,occurred,mac) OVERRIDING SYSTEM VALUE
 VALUES(item.event_id,item.user_id,item.login,item.event,item.occurred,item.mac);
END $$;

-- Учитываем неудачу даже при откате транзакции клиента.
CREATE OR REPLACE FUNCTION public.check_login(n text, proof bytea, nonce bytea) RETURNS bigint LANGUAGE plpgsql
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE u users; expected bytea; diff int=0;
BEGIN
 SELECT * INTO u FROM users WHERE login=n FOR UPDATE;
 IF NOT FOUND OR u.blocked OR u.locked_until>clock_timestamp() THEN RETURN NULL; END IF;
 expected=hmac(nonce,u.password_hash,'sha256');
 -- Все 32 байта проверяются без раннего выхода.
 FOR i IN 0..31 LOOP diff=diff | (get_byte(proof,i) # get_byte(expected,i)); END LOOP;
 IF diff IS DISTINCT FROM 0 THEN
  UPDATE users SET failed=(failed+1)%5,
   locked_until=clock_timestamp()+CASE WHEN failed>=4 THEN interval '5 min' ELSE interval '0' END WHERE login=n;
  PERFORM note(n,'Ошибка входа');
  RETURN NULL;
 END IF;
 UPDATE users SET failed=0 WHERE login=n;
 RETURN u.user_id;
END $$;

CREATE TABLE IF NOT EXISTS public.challenges(pid int PRIMARY KEY,n text,nonce bytea,deadline timestamptz);
CREATE OR REPLACE FUNCTION api.salt(n text) RETURNS text LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE challenge bytea=gen_random_bytes(32);
BEGIN
 IF n IS NULL OR n !~ '^[A-Za-z0-9_-]{3,23}$' THEN RAISE EXCEPTION 'Недопустимый логин'; END IF;
 DELETE FROM challenges WHERE pid=pg_backend_pid() OR deadline<clock_timestamp();
 INSERT INTO challenges VALUES(pg_backend_pid(),n,challenge,clock_timestamp()+interval '60 seconds');
 RETURN encode(coalesce((SELECT salt FROM users WHERE login=n),substring(sign_data('login-salt',to_jsonb(n)) FOR 16))||challenge,'hex');
END $$;
CREATE OR REPLACE FUNCTION api.signin(n text, proof bytea) RETURNS int LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE ident bigint; u users; challenge bytea;
BEGIN
 DELETE FROM sessions WHERE pid=pg_backend_pid() OR seen<clock_timestamp()-interval '10 min';
 DELETE FROM challenges c WHERE c.pid=pg_backend_pid() AND c.n=signin.n AND deadline>clock_timestamp() RETURNING nonce INTO challenge;
 IF NOT FOUND OR octet_length(proof) IS DISTINCT FROM 32 OR n !~ '^[A-Za-z0-9_-]{3,23}$' THEN RETURN NULL; END IF;
 SELECT v INTO ident FROM dblink('dbname=antifraud user=antifraud',
  format('SELECT public.check_login(%L,decode(%L,''hex''),decode(%L,''hex''))',n,encode(proof,'hex'),encode(challenge,'hex'))) AS r(v bigint);
 SELECT * INTO u FROM users WHERE user_id=ident AND login=n AND NOT blocked AND locked_until<=clock_timestamp() FOR SHARE;
 IF NOT FOUND THEN RETURN NULL; END IF;
 INSERT INTO sessions VALUES(pg_backend_pid(),(SELECT backend_start FROM pg_stat_activity WHERE pid=pg_backend_pid()),ident,clock_timestamp());
 PERFORM note(n,'Вход');
 RETURN u.role;
END $$;
CREATE OR REPLACE FUNCTION public.actor(required int DEFAULT -1) RETURNS text LANGUAGE plpgsql AS $$
DECLARE n text;
BEGIN
 UPDATE sessions s SET seen=clock_timestamp() FROM users u WHERE s.pid=pg_backend_pid()
  AND s.started=(SELECT backend_start FROM pg_stat_activity WHERE pid=pg_backend_pid()) AND s.uid=u.user_id AND NOT u.blocked
  AND s.seen>clock_timestamp()-interval '10 min' AND (required=-1 OR u.role=required) RETURNING u.login INTO n;
 IF n IS NULL THEN RAISE EXCEPTION 'Нет доступа или сеанс завершён' USING ERRCODE='42501'; END IF;
 RETURN n;
END $$;
CREATE OR REPLACE FUNCTION api.active() RETURNS int LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE n text;
BEGIN n=actor(); RETURN (SELECT role FROM users WHERE login=n);
EXCEPTION WHEN insufficient_privilege THEN RETURN -1;
END $$;
CREATE OR REPLACE FUNCTION api.logout() RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM note(actor(),'Выход');
 DELETE FROM sessions WHERE pid=pg_backend_pid();
END $$;
CREATE OR REPLACE FUNCTION api.ready() RETURNS boolean LANGUAGE sql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$ SELECT EXISTS(SELECT FROM users) $$;
CREATE OR REPLACE FUNCTION api.add_user(n text, s bytea, h bytea, r int) RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text;
BEGIN
 LOCK TABLE users IN SHARE ROW EXCLUSIVE MODE;
 IF r=-1 AND NOT EXISTS(SELECT FROM users) THEN a=n; ELSE a=actor(0); END IF;
 IF n !~ '^[A-Za-z0-9_-]{3,23}$' OR r NOT BETWEEN -1 AND 2 THEN RAISE EXCEPTION 'Недопустимый логин или роль'; END IF;
 INSERT INTO users(login,salt,password_hash,role,bootstrap) VALUES(n,s,h,greatest(r,0),r=-1);
 PERFORM note(a,'Создан пользователь '||n||', роль '||(ARRAY['Администратор','Оператор','Аналитик'])[greatest(r,0)+1]);
END $$;
CREATE OR REPLACE FUNCTION api.people() RETURNS TABLE(n text,r text,b text) LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN
 PERFORM actor(0);
 RETURN QUERY SELECT login,(ARRAY['Администратор','Оператор','Аналитик'])[role+1],
 CASE WHEN blocked THEN 'да' ELSE 'нет' END FROM users ORDER BY login;
END $$;
CREATE OR REPLACE FUNCTION api.manage(n text, r int) RETURNS void LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
DECLARE a text=actor(0); b boolean;
BEGIN
 IF n=a THEN RAISE EXCEPTION 'Нельзя изменить свою учётную запись'; END IF;
 IF r IS NULL OR r NOT IN (-2,-1,0,1,2) THEN RAISE EXCEPTION 'Неизвестное действие'; END IF;
 -- Повторное подтверждение не должно менять состояние на противоположное.
 UPDATE users SET blocked=CASE WHEN r<0 THEN r=-1 ELSE blocked END,
 role=CASE WHEN r<0 THEN role ELSE r END
 WHERE login=n AND (r>=0 OR blocked<>(r=-1)) RETURNING blocked INTO b;
 IF NOT FOUND THEN RAISE EXCEPTION 'Состояние учётной записи изменилось. Откройте список заново.'; END IF;
 DELETE FROM sessions WHERE uid=(SELECT user_id FROM users WHERE login=n);
 PERFORM note(a,n||CASE WHEN r>=0 THEN ' назначена роль '||(ARRAY['Администратор','Оператор','Аналитик'])[r+1] WHEN b THEN ' заблокирован' ELSE ' разблокирован' END);
END $$;
CREATE OR REPLACE FUNCTION api.events() RETURNS TABLE(t timestamptz,n text,e text) LANGUAGE plpgsql SECURITY DEFINER
SET search_path=pg_catalog,public,pg_temp AS $$
BEGIN PERFORM actor(0); RETURN QUERY SELECT occurred,login,
 CASE WHEN event ~ ' роль [012]$' THEN left(event,-1)||(ARRAY['Администратор','Оператор','Аналитик'])[right(event,1)::int+1]
 ELSE regexp_replace(event,' #[0-9]+','','g') END
 FROM audit_log ORDER BY event_id DESC; END $$;
