CREATE TABLE IF NOT EXISTS users (
	user_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
	role INTEGER NOT NULL DEFAULT 0 CHECK (role BETWEEN 0 AND 2),
	bootstrap BOOLEAN NOT NULL DEFAULT false,
	failed INTEGER NOT NULL DEFAULT 0,
	locked_until TIMESTAMPTZ NOT NULL DEFAULT now(),
	login TEXT UNIQUE NOT NULL CHECK (length(login) BETWEEN 3 AND 23),
	salt BYTEA NOT NULL CHECK (octet_length(salt) = 16),
	password_hash BYTEA NOT NULL CHECK (octet_length(password_hash) = 32),
	blocked BOOLEAN NOT NULL DEFAULT false
);

CREATE UNIQUE INDEX IF NOT EXISTS users_bootstrap ON users(bootstrap) WHERE bootstrap;

CREATE TABLE IF NOT EXISTS transactions (
	txn_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
	account_id BIGINT NOT NULL CHECK (account_id > 0),
	amount BIGINT NOT NULL CHECK (amount > 0),
	timestamp BIGINT NOT NULL CHECK (timestamp BETWEEN 1 AND 4102444799),
	region TEXT NOT NULL CHECK (octet_length(region) BETWEEN 1 AND 7),
	device_id TEXT NOT NULL CHECK (octet_length(device_id) BETWEEN 1 AND 15),
	currency TEXT NOT NULL DEFAULT 'RUB' CHECK (currency = 'RUB'),
	txn_type INTEGER NOT NULL CHECK (txn_type BETWEEN 0 AND 3),
	status INTEGER NOT NULL CHECK (status BETWEEN 0 AND 2),
	archived BOOLEAN NOT NULL DEFAULT false,
	revision INTEGER NOT NULL DEFAULT 1,
	points INTEGER NOT NULL,
	state TEXT NOT NULL,
	mac BYTEA NOT NULL,
	version BIGINT NOT NULL DEFAULT 1,
	rules INTEGER[] NOT NULL CHECK (cardinality(rules) = 5)
);

CREATE INDEX IF NOT EXISTS transactions_account_time ON transactions(account_id, timestamp, txn_id);

CREATE TABLE IF NOT EXISTS audit_log (
	event_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
	user_id BIGINT REFERENCES users(user_id),
	login TEXT NOT NULL,
	event TEXT NOT NULL,
	occurred TIMESTAMPTZ NOT NULL DEFAULT now(),
	mac BYTEA NOT NULL
);

CREATE TABLE IF NOT EXISTS transaction_history (
	history_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
	txn_id BIGINT NOT NULL REFERENCES transactions(txn_id),
	login TEXT NOT NULL,
	reason TEXT NOT NULL CHECK(length(trim(reason)) > 0),
	snapshot JSONB NOT NULL,
	occurred TIMESTAMPTZ NOT NULL DEFAULT now(),
	mac BYTEA NOT NULL
);

CREATE TABLE IF NOT EXISTS reviews (
	review_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
	txn_id BIGINT NOT NULL REFERENCES transactions(txn_id),
	revision INTEGER NOT NULL,
	login TEXT NOT NULL,
	decision TEXT NOT NULL CHECK(decision IN ('На рассмотрении', 'Дополнительная проверка', 'Подозрение снято', 'Подозрение подтверждено')),
	reason TEXT NOT NULL CHECK(length(trim(reason)) > 0),
	occurred TIMESTAMPTZ NOT NULL DEFAULT now(),
	mac BYTEA NOT NULL
);

CREATE INDEX IF NOT EXISTS history_txn_idx ON transaction_history(txn_id, history_id);

CREATE INDEX IF NOT EXISTS review_idx ON reviews(txn_id, revision, review_id);

CREATE TABLE IF NOT EXISTS public.secret(id boolean PRIMARY KEY CHECK(id), k bytea NOT NULL CHECK(octet_length(k) = 32));

CREATE TABLE IF NOT EXISTS public.sessions(pid int PRIMARY KEY, started timestamptz, uid bigint, seen timestamptz);

CREATE TABLE IF NOT EXISTS public.challenges(pid int PRIMARY KEY, n text, nonce bytea, deadline timestamptz);

DO $$
BEGIN
	IF EXISTS(SELECT FROM transactions WHERE rules IS NULL OR cardinality(rules) <> 5) THEN
		RAISE EXCEPTION 'Обнаружены записи без пяти критериев риска. Данные не изменены.';
	END IF;
END
$$;
