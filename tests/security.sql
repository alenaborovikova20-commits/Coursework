\set ON_ERROR_STOP on
BEGIN;
SET LOCAL search_path = pg_catalog, public, pg_temp;
INSERT INTO sessions(pid, started, uid, seen)
SELECT pg_backend_pid(), backend_start, (SELECT user_id FROM users WHERE login = 'root1'), clock_timestamp()
FROM pg_stat_activity WHERE pid = pg_backend_pid();

DO $$
BEGIN
	IF api.verify() <> 0 THEN
		RAISE EXCEPTION 'Исходная проверка не пройдена';
	END IF;
	IF NOT EXISTS(SELECT FROM transactions) OR NOT EXISTS(SELECT FROM transaction_history)
		OR NOT EXISTS(SELECT FROM reviews) THEN
		RAISE EXCEPTION 'Не созданы контрольные данные';
	END IF;
	IF has_table_privilege('af_client', 'public.secret', 'SELECT')
		OR has_function_privilege('af_client', 'public.sign_data(text,jsonb)', 'EXECUTE')
		OR has_function_privilege('af_client', 'public.sign_transaction(bigint)', 'EXECUTE')
		OR has_function_privilege('af_client', 'public.record_history(bigint,text,text,jsonb)', 'EXECUTE') THEN
		RAISE EXCEPTION 'Избыточные права клиентской роли';
	END IF;
END
$$;

SAVEPOINT changed_transaction;
UPDATE transactions SET amount = amount+1 WHERE txn_id = (SELECT min(txn_id) FROM transactions);

DO $$
BEGIN
	IF api.verify() <> 1 THEN
		RAISE EXCEPTION 'Подмена операции не обнаружена';
	END IF;
	BEGIN
		PERFORM api.backup();
		RAISE EXCEPTION 'Резервная копия повреждённых данных разрешена';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Ошибка проверки целостности' THEN
			RAISE;
		END IF;
	END;
END
$$;

DO $$
DECLARE
	t transactions;

BEGIN
	SELECT * INTO t FROM transactions ORDER BY txn_id LIMIT 1;
	BEGIN
		PERFORM api.move(t.txn_id, t.version, NOT t.archived);
		RAISE EXCEPTION 'Архивирование повреждённой операции разрешено';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Запись изменилась или нарушена её целостность' THEN
			RAISE;
		END IF;
	END;
END
$$;
UPDATE sessions SET uid = (SELECT user_id FROM users WHERE login = 'operator') WHERE pid = pg_backend_pid();

DO $$
DECLARE
	t transactions;

BEGIN
	SELECT * INTO t FROM transactions ORDER BY txn_id LIMIT 1;
	BEGIN
		PERFORM api.save(t.account_id, t.amount, t.txn_type, t.txn_id, t.version, 'Контроль');
		RAISE EXCEPTION 'Изменённая запись была подписана повторно';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Нарушена целостность операции' THEN
			RAISE;
		END IF;
	END;
END
$$;
ROLLBACK TO changed_transaction;

SAVEPOINT changed_pending;
UPDATE transactions SET amount = amount+1 WHERE txn_id = (SELECT min(txn_id) FROM transactions
	WHERE NOT archived AND state = 'Ожидает проверки');

DO $$
BEGIN
	IF api.verify() <> 1 THEN
		RAISE EXCEPTION 'Нет изменённой операции для проверки';
	END IF;
END
$$;
UPDATE sessions SET uid = (SELECT user_id FROM users WHERE login = 'analyst') WHERE pid = pg_backend_pid();

DO $$
DECLARE
	t transactions;

BEGIN
	SELECT * INTO t FROM transactions WHERE NOT archived AND state = 'Ожидает проверки' ORDER BY txn_id LIMIT 1;
	BEGIN
		PERFORM api.review(t.txn_id, 'Подозрение снято', 'Контроль', t.version);
		RAISE EXCEPTION 'Проверка повреждённой операции разрешена';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Проверка уже завершена, запись изменилась или нарушена её целостность' THEN
			RAISE;
		END IF;
	END;
END
$$;
ROLLBACK TO changed_pending;

SAVEPOINT changed_history;
UPDATE transaction_history SET reason = 'Проверочная подмена' WHERE history_id = (SELECT min(history_id) FROM transaction_history);

DO $$
BEGIN
	IF api.verify() <> 1 THEN
		RAISE EXCEPTION 'Подмена истории не обнаружена';
	END IF;
END
$$;
ROLLBACK TO changed_history;

SAVEPOINT changed_review;
UPDATE reviews SET reason = 'Проверочная подмена' WHERE review_id = (SELECT min(review_id) FROM reviews);

DO $$
BEGIN
	IF api.verify() <> 1 THEN
		RAISE EXCEPTION 'Подмена решения не обнаружена';
	END IF;
END
$$;
ROLLBACK TO changed_review;

SAVEPOINT changed_audit;
INSERT INTO audit_log(login, event, mac) VALUES('root1', 'Проверочная подмена', ''::bytea);

DO $$
BEGIN
	IF api.verify() <> 1 THEN
		RAISE EXCEPTION 'Поддельная запись аудита не обнаружена';
	END IF;
END
$$;
ROLLBACK TO changed_audit;

DO $$
BEGIN
	BEGIN
		TRUNCATE audit_log;
		RAISE EXCEPTION 'Очистка аудита разрешена';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Аудит доступен только для добавления' THEN
			RAISE;
		END IF;
	END;
END
$$;

SAVEPOINT missing_key;
DELETE FROM secret;

DO $$
BEGIN
	BEGIN
		PERFORM api.verify();
		RAISE EXCEPTION 'Проверка без ключа завершилась успешно';
	EXCEPTION WHEN raise_exception THEN
		IF SQLERRM <> 'Секретный ключ HMAC отсутствует или повреждён' THEN
			RAISE;
		END IF;
	END;
END
$$;
ROLLBACK TO missing_key;

DO $$
DECLARE
	first text;
	second text;

BEGIN
	first = api.salt('unknown_user');
	second = api.salt('unknown_user');
	IF left(first, 32) <> left(second, 32) OR right(first, 64) = right(second, 64) THEN
		RAISE EXCEPTION 'Неверная соль или повторный одноразовый запрос';
	END IF;
	IF api.verify() <> 0 THEN
		RAISE EXCEPTION 'Контрольные изменения не отменились';
	END IF;
END
$$;
ROLLBACK;
\echo 'Проверки HMAC, защиты аудита и прав доступа пройдены'
