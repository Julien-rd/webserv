<?php
// PHP through php-cgi: $_GET and $_POST are filled from QUERY_STRING and stdin.
header("Content-Type: text/html; charset=utf-8");
$name = htmlspecialchars($_POST["name"] ?? $_GET["name"] ?? "stranger");
$method = htmlspecialchars($_SERVER["REQUEST_METHOD"]);
?>
<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>hello.php</title>
<link rel="stylesheet" href="/style.css"></head>
<body><main class="wrap">
<h1>Hello, <?= $name ?>!</h1>
<p class="lead">PHP <?= PHP_VERSION ?> answered a <?= $method ?> request for
<code><?= htmlspecialchars($_SERVER["SCRIPT_NAME"]) ?></code>.</p>
<p><a href="/cgi.html">Back</a></p>
</main></body></html>
