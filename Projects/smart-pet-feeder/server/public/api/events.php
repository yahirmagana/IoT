<?php
declare(strict_types=1);
require_once __DIR__ . '/bootstrap.php';

require_method('GET');

try {
    $days = (int)($_GET['days'] ?? 30);
    if (!in_array($days, [7, 30], true)) {
        $days = 30;
    }
    $since = gmdate('Y-m-d H:i:s', time() - ($days * 86400));

    $stmt = database()->prepare(
        "SELECT event_id,
                DATE_FORMAT(timestamp, '%Y-%m-%dT%H:%i:%sZ') AS timestamp,
                duration_s, ATE_g, code
         FROM FeedingEvents
         WHERE timestamp >= :since
         ORDER BY timestamp ASC, event_id ASC
         LIMIT 1000"
    );
    $stmt->execute([':since' => $since]);
    $events = $stmt->fetchAll();

    foreach ($events as &$event) {
        $event['event_id'] = (int)$event['event_id'];
        $event['duration_s'] = (int)$event['duration_s'];
        $event['ATE_g'] = (float)$event['ATE_g'];
        $event['code'] = (int)$event['code'];
    }
    unset($event);

    json_response(['events' => $events, 'days' => $days]);
} catch (Throwable $error) {
    error_log('events.php: ' . $error->getMessage());
    json_response(['error' => 'Could not load feeding data.'], 500);
}

