<?php
declare(strict_types=1);
require_once __DIR__ . '/bootstrap.php';

require_method('POST');

function interaction_text(array $response): string
{
    if (isset($response['output_text']) && is_string($response['output_text'])) {
        return trim($response['output_text']);
    }

    $parts = [];
    foreach (($response['steps'] ?? []) as $step) {
        if (($step['type'] ?? '') !== 'model_output') {
            continue;
        }
        foreach (($step['content'] ?? []) as $content) {
            if (($content['type'] ?? '') === 'text' &&
                isset($content['text']) &&
                is_string($content['text'])) {
                $parts[] = $content['text'];
            }
        }
    }
    return trim(implode("\n", $parts));
}

try {
    $config = app_config();
    $apiKey = (string)($config['gemini_api_key'] ?? '');
    $model = (string)($config['gemini_model'] ?? 'gemini-3.8-flash');
    if ($apiKey === '' || $apiKey === 'REPLACE_WITH_GEMINI_API_KEY') {
        json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
    }

    $stmt = database()->query(
        "SELECT event_id,
                DATE_FORMAT(timestamp, '%Y-%m-%dT%H:%i:%sZ') AS timestamp,
                duration_s, ATE_g
         FROM FeedingEvents
         WHERE code = 1 AND duration_s > 0 AND ATE_g > 0
         ORDER BY timestamp DESC, event_id DESC
         LIMIT 20"
    );
    $recentDescending = $stmt->fetchAll();
    if (count($recentDescending) === 0) {
        json_response(['analysis' => 'There are no feeding events to analyze yet.']);
    }

    $latest = array_shift($recentDescending);
    $previousCount = count($recentDescending);
    $sumFood = 0.0;
    $sumDuration = 0;
    foreach ($recentDescending as $record) {
        $sumFood += (float)$record['ATE_g'];
        $sumDuration += (int)$record['duration_s'];
    }

    $latestFood = (float)$latest['ATE_g'];
    $latestDuration = (int)$latest['duration_s'];
    $latestSpeed = $latestDuration > 0 ? $latestFood / $latestDuration : 0.0;

    $previousAverage = [
        'event_count' => $previousCount,
        'food_g' => $previousCount > 0 ? $sumFood / $previousCount : null,
        'duration_s' => $previousCount > 0
            ? $sumDuration / $previousCount
            : null,
        'speed_g_per_s' => $sumDuration > 0 ? $sumFood / $sumDuration : null,
    ];

    $data = [
        'latest_event' => [
            'timestamp_utc' => $latest['timestamp'],
            'food_g' => $latestFood,
            'duration_s' => $latestDuration,
            'speed_g_per_s' => $latestSpeed,
        ],
        'average_of_previous_events' => $previousAverage,
        'previous_events' => array_map(static function (array $row): array {
            $duration = (int)$row['duration_s'];
            $food = (float)$row['ATE_g'];
            return [
                'timestamp_utc' => $row['timestamp'],
                'food_g' => $food,
                'duration_s' => $duration,
                'speed_g_per_s' => $duration > 0 ? $food / $duration : null,
            ];
        }, $recentDescending),
    ];

    $systemInstruction =
        'You summarize a pet feeding log for an educational project. ' .
        'Use only the supplied measurements. Compare the latest feeding event ' .
        'with the previous-event averages for duration, food consumed, and ' .
        'eating speed. Mention trends only when supported by the records. ' .
        'Do not diagnose illness. If there are fewer than three previous events, ' .
        'say the baseline is limited. Return exactly two lines: ' .
        'Status: NORMAL or UNUSUAL; and Analysis: one to three concise sentences.';

    $userPrompt =
        'Analyze the latest feeding event against the previous feeding records. ' .
        'Flag a substantial change as UNUSUAL; otherwise use NORMAL. ' .
        'Explain the comparison in plain language. Feeding data follows as JSON:' .
        "\n" . json_encode($data, JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES);

    $request = [
        'model' => $model,
        'input' => $userPrompt,
        'system_instruction' => $systemInstruction,
        'store' => false,
        'stream' => false,
        'background' => false,
        'generation_config' => [
            'max_output_tokens' => 512,
            'thinking_level' => 'low',
            // Gemini 3's recommended default temperature is left unchanged.
        ],
    ];

    $curl = curl_init('https://generativelanguage.googleapis.com/v1beta/interactions');
    if ($curl === false) {
        json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
    }

    curl_setopt_array($curl, [
        CURLOPT_POST => true,
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_CONNECTTIMEOUT => 8,
        CURLOPT_TIMEOUT => 30,
        CURLOPT_HTTPHEADER => [
            'Content-Type: application/json',
            'x-goog-api-key: ' . $apiKey,
        ],
        CURLOPT_POSTFIELDS => json_encode($request, JSON_UNESCAPED_SLASHES),
    ]);

    $rawResponse = curl_exec($curl);
    $httpStatus = (int)curl_getinfo($curl, CURLINFO_HTTP_CODE);
    $curlError = curl_error($curl);
    curl_close($curl);

    if ($rawResponse === false || $httpStatus < 200 || $httpStatus >= 300) {
        error_log('Gemini request failed; HTTP ' . $httpStatus . ' ' . $curlError);
        json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
    }

    $decoded = json_decode($rawResponse, true);
    if (!is_array($decoded) ||
        (($decoded['status'] ?? 'completed') !== 'completed')) {
        error_log('Gemini returned an incomplete response.');
        json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
    }

    $analysis = interaction_text($decoded);
    if ($analysis === '') {
        json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
    }

    json_response(['analysis' => $analysis]);
} catch (Throwable $error) {
    error_log('analyze.php: ' . $error->getMessage());
    json_response(['error' => 'AI analysis is currently unavailable. Please try again.'], 503);
}

