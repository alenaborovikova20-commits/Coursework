ALTER TABLE transactions ADD COLUMN IF NOT EXISTS archived BOOLEAN NOT NULL DEFAULT false;
ALTER TABLE transactions ADD COLUMN IF NOT EXISTS revision INTEGER NOT NULL DEFAULT 1;
CREATE TABLE IF NOT EXISTS transaction_history (
 history_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
 txn_id BIGINT NOT NULL REFERENCES transactions(txn_id),
 login TEXT NOT NULL, reason TEXT NOT NULL CHECK(length(trim(reason))>0),
 snapshot JSONB NOT NULL, occurred TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE IF NOT EXISTS reviews (
 review_id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
 txn_id BIGINT NOT NULL REFERENCES transactions(txn_id), revision INTEGER NOT NULL,
 login TEXT NOT NULL, decision TEXT NOT NULL CHECK(decision IN ('Дополнительная проверка','Подозрение снято','Подозрение подтверждено')),
 reason TEXT NOT NULL CHECK(length(trim(reason))>0), occurred TIMESTAMPTZ NOT NULL DEFAULT now()
);
ALTER TABLE users ADD COLUMN IF NOT EXISTS blocked BOOLEAN NOT NULL DEFAULT false;
ALTER TABLE reviews DROP CONSTRAINT IF EXISTS reviews_decision_check;
ALTER TABLE reviews ADD CONSTRAINT reviews_decision_check CHECK(decision IN ('На рассмотрении','Дополнительная проверка','Подозрение снято','Подозрение подтверждено'));
