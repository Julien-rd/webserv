// Lists /uploads/ (the server's autoindex page) and deletes files with fetch(DELETE).
async function refresh() {
  const table = document.getElementById("files");
  const html = await (await fetch("/uploads/", { cache: "no-store" })).text();
  const links = [...new DOMParser().parseFromString(html, "text/html").querySelectorAll("pre a")]
    .map(a => a.getAttribute("href"))
    .filter(href => href !== "../" && !href.endsWith("/"));
  table.innerHTML = "";
  if (links.length === 0) {
    table.innerHTML = "<tr><td>No uploads yet.</td></tr>";
    return;
  }
  for (const href of links) {
    const row = table.insertRow();
    const name = decodeURIComponent(href);
    row.insertCell().innerHTML = `<a href="/uploads/${href}"></a>`;
    row.cells[0].firstChild.textContent = name;
    const button = document.createElement("button");
    button.className = "danger";
    button.textContent = "DELETE";
    button.onclick = async () => {
      const response = await fetch("/uploads/" + href, { method: "DELETE" });
      button.textContent = response.status + " " + response.statusText;
      setTimeout(refresh, 700);
    };
    row.insertCell().appendChild(button);
  }
}
refresh();
