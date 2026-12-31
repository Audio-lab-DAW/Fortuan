// Amazon signs every request with the key (Signature Version 4). Only what sending one mail needs.
import { bytes } from './util.js';

const hex = b => [...new Uint8Array(b)].map(x => x.toString(16).padStart(2, '0')).join('');
const hash = async s => hex(await crypto.subtle.digest('SHA-256', bytes(s)));
const mac = async (key, s) => new Uint8Array(await crypto.subtle.sign('HMAC', await crypto.subtle.importKey('raw', key, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']), bytes(s)));

export async function signAws(env, message, now = new Date()) {
  const region = env.SES_REGION || 'eu-central-1', host = `email.${region}.amazonaws.com`, path = '/v2/email/outbound-emails';
  const body = JSON.stringify(message), at = now.toISOString().replace(/[-:]|\.\d{3}/g, ''), scope = `${at.slice(0, 8)}/${region}/ses/aws4_request`;
  const signed = 'content-type;host;x-amz-date';
  const request = `POST\n${path}\n\ncontent-type:application/json\nhost:${host}\nx-amz-date:${at}\n\n${signed}\n${await hash(body)}`;
  let key = bytes('AWS4' + env.SES_SECRET);
  for (const part of scope.split('/')) key = await mac(key, part);
  const signature = hex(await mac(key, `AWS4-HMAC-SHA256\n${at}\n${scope}\n${await hash(request)}`));
  return { url: `https://${host}${path}`, init: { method: 'POST', body, headers: { 'content-type': 'application/json', 'x-amz-date': at, authorization: `AWS4-HMAC-SHA256 Credential=${env.SES_KEY_ID}/${scope}, SignedHeaders=${signed}, Signature=${signature}` } } };
}
