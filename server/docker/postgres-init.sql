-- Development/test roles (docker-compose and CI). Passwords are development-only placeholders.
-- Owner: owns schema objects, runs migrations; BYPASSRLS so owner-run SECURITY DEFINER helpers see past FORCE RLS.
CREATE ROLE blueberry_owner LOGIN PASSWORD 'blueberry_owner_dev' NOSUPERUSER BYPASSRLS;
-- Application: everything the API and workers do; subject to row-level security.
CREATE ROLE blueberry_app LOGIN PASSWORD 'blueberry_app_dev' NOSUPERUSER NOBYPASSRLS;
CREATE DATABASE blueberry OWNER blueberry_owner;
\connect blueberry
ALTER SCHEMA public OWNER TO blueberry_owner;
