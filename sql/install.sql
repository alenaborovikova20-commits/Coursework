\set ON_ERROR_STOP on
BEGIN;
SET LOCAL client_min_messages=warning;
\ir init.sql
\ir upgrade.sql
CREATE EXTENSION IF NOT EXISTS pgcrypto;
CREATE EXTENSION IF NOT EXISTS dblink;
REVOKE CREATE ON SCHEMA public FROM PUBLIC;
REVOKE TEMP ON DATABASE antifraud FROM PUBLIC;
REVOKE ALL ON ALL FUNCTIONS IN SCHEMA public FROM PUBLIC;
REVOKE ALL ON ALL TABLES IN SCHEMA public FROM PUBLIC;
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_roles WHERE rolname='af_client') THEN CREATE ROLE af_client LOGIN; END IF;
END $$;
\getenv pass AF_PASS
ALTER ROLE af_client PASSWORD :'pass';
ALTER ROLE af_client SET timezone='UTC';
ALTER ROLE af_client SET idle_in_transaction_session_timeout='30s';
CREATE SCHEMA IF NOT EXISTS api;
REVOKE ALL ON ALL FUNCTIONS IN SCHEMA api FROM PUBLIC;
REVOKE ALL ON SCHEMA api FROM PUBLIC;
GRANT USAGE ON SCHEMA api TO af_client;
ALTER DEFAULT PRIVILEGES REVOKE EXECUTE ON FUNCTIONS FROM PUBLIC;
SET LOCAL search_path=pg_catalog,public,pg_temp;
\ir access.sql
\ir operations.sql
\ir copies.sql
DROP FUNCTION IF EXISTS api.json_backup();
DROP FUNCTION IF EXISTS api.json_restore(jsonb,text);
GRANT EXECUTE ON ALL FUNCTIONS IN SCHEMA api TO af_client;
COMMIT;
