// Accounts, on the server:  node cli.mjs invite <name> | list | remove <name> --yes
// Run it as the service's own user, with the same LOOPCAKE_DATA.
import { Store } from './store.mjs';
import { dataDir, quota, baseUrl } from './config.mjs';

const [command, name, flag] = process.argv.slice(2), store = new Store(dataDir, { quota });
try {
  if (command === 'invite' && name) {
    // (after #: the part of a link that is never sent to the server, so it is in no log)
    console.log(`Invite for ${name}, valid for 7 days, works once:\n${baseUrl}/app/#invite=${store.invite(name)}`);
  } else if (command === 'list') {
    for (const u of store.names()) console.log(`${u.name}\t${(u.used / 1048576).toFixed(1)} MB\tsince ${new Date(u.created).toISOString().slice(0, 10)}`);
  } else if (command === 'remove' && name && flag === '--yes') {
    console.log(store.remove(name) ? `Removed ${name} with all projects.` : `There is no account ${name}.`);
  } else {
    console.log('Usage: node cli.mjs invite <name> | list | remove <name> --yes   (remove deletes the projects too)');
    process.exitCode = 1;
  }
} catch (e) { console.error(e.message); process.exitCode = 1; }
