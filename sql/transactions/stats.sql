SELECT total,
	replace(replace(to_char(amount_rub, 'FM999,999,999,999,999,999,999,999,999,999,999,999,990.00'), ',', ' '), '.', ','),
	large, high, confirmed
FROM api.stats(nullif($1, '')::bigint);
