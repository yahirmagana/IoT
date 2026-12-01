<?php
// Copy to config.php and fill in values. Keep config.php outside the web root
// and do not commit it to Git.
return [
    'db_host' => 'localhost',
    'db_name' => 'smart_pet_feeder',
    'db_user' => 'REPLACE_WITH_DATABASE_USER',
    'db_password' => 'REPLACE_WITH_DATABASE_PASSWORD',

    // Must exactly match DEVICE_TOKEN in firmware/include/user_config.h.
    'device_token' => 'REPLACE_WITH_A_LONG_RANDOM_TOKEN',

    // Keep the Gemini key on the PHP server only. Never put it in app.js
    // or ESP8266 firmware.
    'gemini_api_key' => 'REPLACE_WITH_GEMINI_API_KEY',
    'gemini_model' => 'gemini-3.8-flash',
];

