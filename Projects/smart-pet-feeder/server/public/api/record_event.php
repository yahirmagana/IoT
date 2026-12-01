<?php
declare(strict_types=1);
require_once __DIR__ . '/bootstrap.php';

require_method('POST');

try {
    $config = app_config();
    $providedToken = $_SERVER['HTTP_X_DEVICE_TOKEN'] ?? '';
    $expectedToken = (string)($config['device_token'] ?? '');

    if ($expectedToken === '' ||
        $expectedToken === 'REPLACE_WITH_A_LONG_RANDOM_TOKEN' ||
        !hash_equals($expectedToken, (string)$providedToken)) {
        json_response(['error' => 'Unauthorized device.'], 401);
    }

    $idempotencyKey = (string)($_SERVER['HTTP_IDEMPOTENCY_KEY'] ?? '');
    if (!preg_match('/^[A-Za-z0-9_-]{10,36}$/', $idempotencyKey)) {
        json_response(['error' => 'Missing or invalid event key.'], 400);
    }

    $body = file_get_contents('php://input');
    $event = json_decode($body === false ? '' : $body, true);
    if (!is_array($event) ||
        !isset($event['duration_s'], $event['ATE_g'], $event['code']) ||
        !is_numeric($event['duration_s']) ||
        !is_numeric($event['ATE_g']) ||
        !is_numeric($event['code'])) {
        json_response(['error' => 'Expected duration_s, ATE_g, and code.'], 400);
    }

    $duration = (int)$event['duration_s'];
    $ate = (float)$event['ATE_g'];
    $code = (int)$event['code'];

    if (!is_finite($ate) || $ate < 0 || $ate > 100000) {
        json_response(['error' => 'ATE_g is outside the accepted range.'], 400);
    }
    if ($code === -1) {
        if ($duration !== -1) {
            json_response(['error' => 'Refill duration must be -1.'], 400);
        }
    } elseif ($code === 1) {
        if ($duration < 1 || $duration > 86400 || $ate <= 0) {
            json_response(['error' => 'Invalid feeding event values.'], 400);
        }
    } else {
        json_response(['error' => 'code must be -1 or 1.'], 400);
    }

    $pdo = database();
    $stmt = $pdo->prepare(
        'INSERT INTO FeedingEvents
          (duration_s, ATE_g, code, device_event_key)
         VALUES (:duration_s, :ate_g, :code, :event_key)
         ON DUPLICATE KEY UPDATE event_id = LAST_INSERT_ID(event_id)'
    );
    $stmt->execute([
        ':duration_s' => $duration,
        ':ate_g' => number_format($ate, 2, '.', ''),
        ':code' => $code,
        ':event_key' => $idempotencyKey,
    ]);

    $inserted = $stmt->rowCount() === 1;
    json_response([
        'ok' => true,
        'duplicate' => !$inserted,
        'event_id' => (int)$pdo->lastInsertId(),
    ]);
} catch (Throwable $error) {
    error_log('record_event.php: ' . $error->getMessage());
    json_response(['error' => 'Could not save the event.'], 500);
}

