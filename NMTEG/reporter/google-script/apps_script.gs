// Receives game crash reports and mails them to the owner of this script.
// It only sends mail to the address below. It does not read any mail.
var TO = 'YOUR-MAIL@example.com';
var MAX_PER_HOUR = 20;               // mails per hour
var MAX_ZIP = 5 * 1024 * 1024;       // 5 MB per file
var MAX_TEXT = 20000;

// Open the link in a browser: it must show "Working".
function doGet() {
  return answer('Working. The game sends its crash reports here.');
}

// The game sends: {"app":"NMTEG","version":"...","text":"...","fileName":"...","zip":"<base64>"}
function doPost(e) {
  try {
    if (!e || !e.postData || !e.postData.contents) return answer('ERROR empty');
    if (e.postData.contents.length > MAX_ZIP * 1.4 + MAX_TEXT * 6) return answer('ERROR too big');
    var r = JSON.parse(e.postData.contents);
    if (!r || r.app !== 'NMTEG' || typeof r.text !== 'string') return answer('ERROR format');

    var files = [];
    if (r.zip) {
      var bytes = Utilities.base64Decode(String(r.zip));
      if (bytes.length > MAX_ZIP) return answer('ERROR too big');
      if (bytes.length < 4 || bytes[0] !== 0x50 || bytes[1] !== 0x4B) return answer('ERROR not a zip');
      var name = String(r.fileName || 'report').replace(/\.zip$/i, '').replace(/[^A-Za-z0-9_-]/g, '_').substring(0, 60);
      files.push(Utilities.newBlob(bytes, 'application/zip', name + '.zip'));
    }
    if (!allowed()) return answer('ERROR limit');
    var version = String(r.version || '?').replace(/[^A-Za-z0-9 ._-]/g, '').substring(0, 40);
    MailApp.sendEmail({
      to: TO,
      name: 'Game reports',
      subject: 'Game crash, version ' + version,
      body: r.text.substring(0, MAX_TEXT),
      attachments: files
    });
    return answer('OK');
  } catch (err) {
    return answer('ERROR server');
  }
}

// Press "Run" once during setup: Google asks for permission, then a test mail arrives.
function test() {
  MailApp.sendEmail({ to: TO, name: 'Game reports', subject: 'Test: game crash reports', body: 'If you can read this, the mails arrive.' });
}

function allowed() {
  var lock = LockService.getScriptLock();
  lock.waitLock(10000);
  try {
    var p = PropertiesService.getScriptProperties();
    var hour = String(Math.floor(Date.now() / 3600000));
    var n = p.getProperty('hour') === hour ? Number(p.getProperty('count') || 0) : 0;
    if (n >= MAX_PER_HOUR || MailApp.getRemainingDailyQuota() < 1) return false;
    p.setProperties({ hour: hour, count: String(n + 1) });
    return true;
  } finally {
    lock.releaseLock();
  }
}

function answer(text) {
  return ContentService.createTextOutput(text).setMimeType(ContentService.MimeType.TEXT);
}
