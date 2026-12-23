// Settings of the service and the command line, from the environment.
import os from 'node:os';
import path from 'node:path';

export const dataDir = path.resolve(process.env.LOOPCAKE_DATA || path.join(os.homedir(), '.loopcake-cloud'));
export const quota = (Number(process.env.LOOPCAKE_QUOTA_MB) || 100) * 1024 * 1024;
export const baseUrl = (process.env.LOOPCAKE_BASE_URL || 'http://127.0.0.1:8790').replace(/\/$/, '');
