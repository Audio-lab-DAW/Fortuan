// The sign-in mail: one button. Under it, small, the code in its own strip for when the button cannot work.
import { esc } from './util.js';

export function letter(code, computer, link) {
  const c = `${code.slice(0, 3)} ${code.slice(3)}`, how = link ? 'Button not working? Type this code in Fortuan:' : 'Type this code in Fortuan:';
  // A phone, drawn with borders: mail apps show no drawings, and many hold pictures back.
  const phone = '<div class="dim" style="width:11px;height:18px;border:2px solid #5c5c63;border-radius:3px"><div style="width:5px;height:1px;margin:13px auto 0;background:#5c5c63"></div></div>';
  const button = link ? `<tr><td style="padding:0 24px"><a href="${esc(link)}" style="display:block;background:#2f6fe6;color:#ffffff;text-decoration:none;border-radius:3px;padding:15px 0;font-size:16px;font-weight:600">Sign in to Fortuan</a></td></tr>
<tr><td class="dim" style="padding:10px 24px 0;font-size:13px;color:#5c5c63">Press it on ${esc(computer)}.</td></tr>` : '';
  return {
    subject: 'Sign in to Fortuan',
    text: `${link ? `Sign in on ${computer}:\n${link}\n\n` : ''}${how} ${c}\n\nWorks once, for 15 minutes. Never share it. Not you? Do nothing.`,
    html: `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="color-scheme" content="light dark">
<style>@media (prefers-color-scheme:dark){.bg{background:#0e0f10!important}.card{background:#1e1f20!important;border-color:#2d2e2f!important}.ink{color:#e4e4e6!important}.dim{color:#acacad!important}.strip{background:#0e0f10!important}}</style></head>
<body class="bg" style="margin:0;background:#f2f2f4;font-family:Inter,system-ui,-apple-system,'Segoe UI',sans-serif">
<table role="presentation" width="100%" cellpadding="0" cellspacing="0"><tr><td align="center" style="padding:28px 12px">
<table role="presentation" class="card" width="100%" cellpadding="0" cellspacing="0" style="max-width:360px;background:#ffffff;border:1px solid #dcdce0;border-radius:3px;text-align:center">
<tr><td class="ink" style="padding:24px 24px 18px;font-size:15px;font-weight:600;color:#161618">Fortuan</td></tr>
${button}
<tr><td style="padding:22px 12px 0"><table role="presentation" class="strip" width="100%" cellpadding="0" cellspacing="0" style="background:#f2f2f4;border-radius:3px;text-align:left"><tr>
<td width="15" style="padding:12px 10px 12px 12px;vertical-align:middle">${phone}</td>
<td class="dim" style="padding:10px 12px 10px 0;font-size:12px;color:#5c5c63">${how}<br><span class="ink" style="font-size:17px;font-weight:600;letter-spacing:2px;color:#161618">${c}</span></td></tr></table></td></tr>
<tr><td class="dim" style="padding:16px 24px 22px;font-size:12px;color:#5c5c63">Works once, for 15 minutes. Never share it.<br>Not you? Do nothing.</td></tr>
</table></td></tr></table></body></html>`
  };
}
