// Pega este codigo en https://script.google.com (Proyecto nuevo) y publicalo como "Aplicacion web".
// Recibe el comentario / informe de McMods y te lo manda a tu Gmail.
function doPost(e) {
  var d = {};
  try { d = JSON.parse(e.postData.contents); } catch (x) { d = { report: String(e.postData && e.postData.contents) }; }
  MailApp.sendEmail({
    to: "zinoughz22@gmail.com",
    subject: d._subject || "McMods report",
    body: d.report || ""
  });
  return ContentService.createTextOutput(JSON.stringify({ success: "true" })).setMimeType(ContentService.MimeType.JSON);
}
