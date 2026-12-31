-- Where the asking app is and when it last waited, so the mail's button never ends in a browser error.
ALTER TABLE requests ADD COLUMN ip TEXT;
ALTER TABLE requests ADD COLUMN polled INTEGER;
