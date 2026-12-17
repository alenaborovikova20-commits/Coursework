SELECT p::text, p->>'mac' FROM api.backup() AS p;
