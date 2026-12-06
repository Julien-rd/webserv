#include "../../Logger/Logger.hpp"
#include "HttpResponse.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

// POST to a location with "upload_store <dir>;" saves the body in <dir>:
//   multipart/form-data (browser forms, curl -F): every part with a filename is saved
//   anything else (curl --data-binary @f URL/name): the body is saved under the last
//   path segment of the URI, or under a generated name if the URI ends with '/'.
// Existing files are never overwritten: "a.txt" becomes "a-1.txt", "a-2.txt", ...

static std::string lower(std::string s) {
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return s;
}

// Keeps letters, digits, '.', '-', '_' and drops any directory part ("../../x" -> "x").
static std::string sanitizeFilename(const std::string &name) {
    std::string base = name.substr(name.find_last_of("/\\") + 1);
    std::string out;
    for (size_t i = 0; i < base.size() && out.size() < 128; ++i) {
        unsigned char c = static_cast<unsigned char>(base[i]);
        out += (std::isalnum(c) || c == '.' || c == '-' || c == '_') ? static_cast<char>(c) : '_';
    }
    while (!out.empty() && out[0] == '.')  // no hidden files, no "." or ".."
        out.erase(0, 1);
    return out;
}

static std::string extensionFor(const std::string &contentType) {
    std::string type = lower(contentType.substr(0, contentType.find(';')));
    if (type == "text/plain")
        return ".txt";
    if (type == "text/html")
        return ".html";
    if (type == "application/json")
        return ".json";
    if (type == "image/png")
        return ".png";
    if (type == "image/jpeg")
        return ".jpg";
    if (type == "image/gif")
        return ".gif";
    return ".bin";
}

static std::string generatedName(const std::string &extension) {
    static unsigned long counter = 0;
    std::ostringstream   ss;
    ss << "upload-" << time(NULL) << "-" << ++counter << extension;
    return ss.str();
}

static std::string uniqueName(const std::string &dir, const std::string &wanted) {
    if (access((dir + "/" + wanted).c_str(), F_OK) != 0)
        return wanted;
    size_t      dot = wanted.rfind('.');
    std::string stem = dot == std::string::npos || dot == 0 ? wanted : wanted.substr(0, dot);
    std::string ext = dot == std::string::npos || dot == 0 ? "" : wanted.substr(dot);
    for (int i = 1; i < 10000; ++i) {
        std::ostringstream candidate;
        candidate << stem << "-" << i << ext;
        if (access((dir + "/" + candidate.str()).c_str(), F_OK) != 0)
            return candidate.str();
    }
    return generatedName(ext);
}

// Returns the name the file was saved as, or "" if it could not be written.
static std::string saveFile(const std::string &dir, const std::string &wanted, const char *data,
                            size_t size) {
    std::string   name = uniqueName(dir, wanted);
    std::string   path = dir + "/" + name;
    std::ofstream out(path.c_str(), std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out.is_open())
        return "";
    if (size)
        out.write(data, size);
    out.close();
    if (!out) {
        std::remove(path.c_str());
        return "";
    }
    log(Level::INFO, "upload saved as " + path);
    return name;
}

static bool boundaryOf(const std::string &contentType, std::string &boundary) {
    size_t pos = lower(contentType).find("boundary=");
    if (pos == std::string::npos)
        return false;
    boundary = contentType.substr(pos + 9);
    boundary = boundary.substr(0, boundary.find(';'));
    if (boundary.size() >= 2 && boundary[0] == '"' && boundary[boundary.size() - 1] == '"')
        boundary = boundary.substr(1, boundary.size() - 2);
    return !boundary.empty() && boundary.size() <= 70;
}

// filename="..." from the part's Content-Disposition header ("" for normal form fields)
static std::string partFilename(const std::string &partHeaders) {
    std::string lowerHeaders = lower(partHeaders);
    size_t      line = lowerHeaders.find("content-disposition:");
    if (line == std::string::npos)
        return "";
    size_t lineEnd = lowerHeaders.find("\r\n", line);
    size_t pos = lowerHeaders.find("filename=\"", line);
    if (pos == std::string::npos || (lineEnd != std::string::npos && pos > lineEnd))
        return "";
    pos += 10;
    size_t end = partHeaders.find('"', pos);
    if (end == std::string::npos)
        return "";
    return partHeaders.substr(pos, end - pos);
}

static int saveMultipart(const std::string &body, const std::string &boundary,
                         const std::string &dir, std::vector<std::string> &saved) {
    const std::string delimiter = "--" + boundary;
    size_t            pos = body.find(delimiter);
    if (pos == std::string::npos)
        return 400;
    while (true) {
        pos += delimiter.size();
        if (body.compare(pos, 2, "--") == 0)  // closing delimiter
            break;
        if (body.compare(pos, 2, "\r\n") != 0)
            return 400;
        pos += 2;
        size_t headersEnd = body.find("\r\n\r\n", pos);
        if (headersEnd == std::string::npos)
            return 400;
        size_t contentStart = headersEnd + 4;
        size_t next = body.find("\r\n" + delimiter, contentStart);
        if (next == std::string::npos)
            return 400;
        std::string filename = partFilename(body.substr(pos, headersEnd - pos));
        if (!filename.empty()) {  // an empty file input sends filename=""
            std::string wanted = sanitizeFilename(filename);
            if (wanted.empty())
                wanted = generatedName(".bin");
            std::string name = saveFile(dir, wanted, body.data() + contentStart, next - contentStart);
            if (name.empty())
                return 500;
            saved.push_back(name);
        }
        pos = next + 2;
    }
    return saved.empty() ? 400 : 201;  // a form without any file
}

int HttpResponse::upload(const HttpRequest &request, std::vector<std::string> &saved) {
    const std::string &dir = request.getLocation()->uploadStore;
    if (access(dir.c_str(), W_OK) != 0) {
        log(Level::WARNING, "upload_store " + dir + " is not a writable directory");
        return 500;
    }
    const std::vector<char> &body = request.getBody();
    std::string              contentType = request.getHeader("content-type");
    std::string              boundary;

    if (lower(contentType).compare(0, 19, "multipart/form-data") == 0) {
        if (!boundaryOf(contentType, boundary))
            return 400;
        return saveMultipart(std::string(body.begin(), body.end()), boundary, dir, saved);
    }
    const std::string &uri = request.getUri();
    std::string        wanted = sanitizeFilename(uri.substr(uri.rfind('/') + 1));
    if (wanted.empty())
        wanted = generatedName(extensionFor(contentType));
    std::string name = saveFile(dir, wanted, body.empty() ? "" : &body[0], body.size());
    if (name.empty())
        return 500;
    saved.push_back(name);
    return 201;
}

// 201 Created: Location of the (first) file and a small page linking every saved file.
// The links assume the upload_store is the directory this URI maps to (the usual setup).
void HttpResponse::uploadBody(const HttpRequest &request, const std::vector<std::string> &names) {
    const std::string &uri = request.getUri();
    std::string        dirUri = uri.substr(0, uri.rfind('/') + 1);
    std::ostringstream html;

    _extraHeaders += "Location: " + percentEncodePath(dirUri + names[0]) + "\r\n";
    html << "<!DOCTYPE html>\n<html>\n<head><meta charset=\"utf-8\"><title>201 Created</title>"
         << "</head>\n<body>\n<h1>201 Created</h1>\n<ul>\n";
    for (size_t i = 0; i < names.size(); ++i)
        html << "<li><a href=\"" << percentEncodePath(dirUri + names[i]) << "\">"
             << escapeHtml(names[i]) << "</a></li>\n";
    html << "</ul>\n<p><a href=\"" << percentEncodePath(dirUri) << "\">back</a></p>\n</body>\n</html>\n";
    std::string body = html.str();
    _responseBody.assign(body.begin(), body.end());
}
