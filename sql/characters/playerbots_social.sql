-- Ownership records for bot-created guilds and temporary social groups.
-- The module creates these tables lazily when the corresponding feature is enabled.
CREATE TABLE IF NOT EXISTS `playerbots_social_guilds` (
  `guildId` INT UNSIGNED NOT NULL,
  `founderGuid` INT UNSIGNED NOT NULL,
  PRIMARY KEY (`guildId`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

CREATE TABLE IF NOT EXISTS `playerbots_social_groups` (
  `groupId` INT UNSIGNED NOT NULL COMMENT 'Native group database storage ID',
  `leaderGuid` INT UNSIGNED NOT NULL,
  `raid` TINYINT UNSIGNED NOT NULL,
  `expiresAt` BIGINT UNSIGNED NOT NULL,
  PRIMARY KEY (`groupId`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- A charter journey resumes through native petition and inventory records.
CREATE TABLE IF NOT EXISTS `playerbots_social_charters` (
  `ownerGuid` INT UNSIGNED NOT NULL,
  `registrarGuid` INT UNSIGNED NOT NULL COMMENT 'World creature spawn ID',
  `expiresAt` BIGINT UNSIGNED NOT NULL,
  `petitionGuid` INT UNSIGNED NOT NULL DEFAULT 0,
  `submitted` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`ownerGuid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
