// Passkeys (WebAuthn) with the browser's own Web Crypto, no library. No attestation is asked.
import { bytes, unb64, b64, sha } from './util.js';

const ALG = { '-7': [{ name: 'ECDSA', namedCurve: 'P-256' }, { name: 'ECDSA', hash: 'SHA-256' }], '-257': [{ name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' }, { name: 'RSASSA-PKCS1-v1_5' }] };

async function check(cred, type, challenge, origin, verifyUser = false) {
  const client = JSON.parse(new TextDecoder().decode(unb64(cred.client))), data = unb64(cred.data);
  if (client.type !== type || client.challenge !== challenge || client.origin !== origin) throw new Error('not for this sign-in');
  if (b64(data.slice(0, 32)) !== await sha(new URL(origin).hostname)) throw new Error('not for this address');
  if (data.length < 37 || !(data[32] & 1)) throw new Error('nobody there');
  if (verifyUser && !(data[32] & 4)) throw new Error('user not verified');
  return data;
}
const load = (alg, key, use) => crypto.subtle.importKey('spki', unb64(key), ALG[alg][0], false, use);

export async function created(cred, challenge, origin) {
  await check(cred, 'webauthn.create', challenge, origin);
  if (!ALG[cred.alg] || !/^[\w-]{16,400}$/.test(cred.id)) throw new Error('unknown kind');
  await load(cred.alg, cred.key, ['verify']);
  return { id: cred.id, alg: cred.alg, key: cred.key };
}

// ECDSA signatures arrive as DER; Web Crypto wants the two numbers side by side.
function raw(der) {
  const out = new Uint8Array(64);
  let at = 2;
  for (const half of [0, 32]) {
    const len = der[at + 1]; let n = der.slice(at + 2, at + 2 + len);
    while (n.length > 32) n = n.slice(1);
    out.set(n, half + 32 - n.length); at += 2 + len;
  }
  return out;
}

export async function used(cred, stored, challenge, origin, { verifyUser = false } = {}) {
  const data = await check(cred, 'webauthn.get', challenge, origin, verifyUser);
  const signed = new Uint8Array([...data, ...new Uint8Array(await crypto.subtle.digest('SHA-256', unb64(cred.client)))]);
  const sig = unb64(cred.signature);
  if (!await crypto.subtle.verify(ALG[stored.alg][1], await load(stored.alg, stored.key, ['verify']), stored.alg === -7 ? raw(sig) : sig, signed)) throw new Error('wrong signature');
}

// The page's side, sent along with the pages that need it.
export const SCRIPT = `const d=s=>Uint8Array.from(atob(s.replace(/-/g,'+').replace(/_/g,'/')),c=>c.charCodeAt(0)),
e=b=>btoa(String.fromCharCode(...new Uint8Array(b))).replace(/\\+/g,'-').replace(/\\//g,'_').replace(/=+$/,''),
b=document.getElementById('pk'),say=t=>document.getElementById('said').textContent=t;
if(!window.PublicKeyCredential)b.hidden=true;
b.onclick=async()=>{try{const make=b.dataset.make==='1',post=(u,v)=>fetch(u,{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(v)}).then(r=>r.json());
const o=await post('/passkey/challenge',{t:b.dataset.t});if(o.error)return say(o.error);
const c=make?await navigator.credentials.create({publicKey:{challenge:d(o.challenge),rp:{name:'Fortuan'},user:{id:d(o.user),name:o.name,displayName:o.name},pubKeyCredParams:[{type:'public-key',alg:-7},{type:'public-key',alg:-257}],authenticatorSelection:{residentKey:'required',userVerification:'preferred'}}})
:await navigator.credentials.get({publicKey:{challenge:d(o.challenge),userVerification:'preferred'}});
const r=c.response,v={t:b.dataset.t,id:e(c.rawId),client:e(r.clientDataJSON),data:e(make?r.getAuthenticatorData():r.authenticatorData)};
if(make){v.key=e(r.getPublicKey());v.alg=r.getPublicKeyAlgorithm()}else v.signature=e(r.signature);
const done=await post(make?'/passkey/add':'/passkey/use',v);if(done.next)location.href=done.next;else say(done.error||'Passkey saved');if(make&&!done.error)b.hidden=true}catch(x){say('The passkey was cancelled or did not work. Use another way in.')}};`;
