SELECT txn_id, account_id, amount, timestamp, txn_type, revision, version, points, state,
	rules[1], rules[2], rules[3], rules[4], rules[5] FROM api.journal() ORDER BY timestamp, txn_id;
