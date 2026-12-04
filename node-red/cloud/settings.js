// Node-RED settings for the cloud copy of the T28 project.
// Passwords come from .env as bcrypt hashes; nothing secret lives in this file.
module.exports = {
    flowFile: 'flows.json',
    credentialSecret: process.env.NR_CREDENTIAL_SECRET,
    uiPort: 1880,
    // Editor login
    adminAuth: {
        type: 'credentials',
        users: [{ username: process.env.NR_USER || 'admin', password: process.env.NR_PASS_HASH, permissions: '*' }]
    },
    // Dashboard (/t28/workshop) and CSV download (/t28/logs) login
    httpNodeAuth: { user: process.env.NR_USER || 'admin', pass: process.env.NR_PASS_HASH },
    functionExternalModules: true,
    functionGlobalContext: {},
    logging: { console: { level: 'info', metrics: false, audit: false } },
    editorTheme: { projects: { enabled: false } }
};
