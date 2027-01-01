# Loopcake cloud storage

Stores project files for the web app and the Windows app. Accounts are by invitation, projects are private,
each person has 100 MB and the last 10 versions of every project are kept. QA and LIVE have separate accounts and data.

## Install or update (on the server)

The deploy runner only publishes the web pages, so the service is installed by hand, and again whenever a file in
this folder changes. Copy the folder to the server, then run the script there:

    scp -r server <you>@<server>:loopcake-cloud-setup
    sudo bash loopcake-cloud-setup/setup-cloud.sh

Run `setup-stages.sh` first if it has not been run. Running it again later rewrites Loopcake's web server file
(`/etc/caddy/sites/loopcake.caddy`) without `/api/`, so run `setup-cloud.sh` after it.

## Accounts

    sudo loopcake-cloud live invite anna       # prints a link: valid 7 days, works once
    sudo loopcake-cloud live list
    sudo loopcake-cloud live remove anna --yes # deletes the projects too

A forgotten password: invite the same name again. The link sets a new password and keeps the projects.

## Backups

Everything is in `/var/lib/loopcake-cloud`. Keep a copy off the server, for example nightly:

    sudo tar czf loopcake-cloud-$(date +%F).tar.gz -C /var/lib loopcake-cloud

The archive holds other people's projects and password hashes: keep it private.

## Before inviting others

The privacy page still says there are no accounts and nothing is uploaded. It has to name the account (name and
password hash), the stored projects, the server logs, the backups and how to have the account deleted
("Cloud account..." in the app).

## Logs and local testing

    journalctl -u loopcake-cloud@live
    node server/test_cloud.mjs
    node server/cloud.mjs --static web    # http://127.0.0.1:8790/app/
