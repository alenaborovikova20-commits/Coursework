SELECT floor(extract(epoch FROM t))::bigint, n, e, info FROM api.history($1);
