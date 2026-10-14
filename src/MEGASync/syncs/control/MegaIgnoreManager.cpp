#include "MegaIgnoreManager.h"

#include "MegaApplication.h"
#include "Platform.h"
#include "Preferences.h"
#include "SyncController.h"
#include <Utilities.h>

#include <QApplication>
#include <QChar>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

#include <utility>

MegaIgnoreManager::MegaIgnoreManager(const QString& syncLocalFolder, bool createDefaultIfNotExist)
{
    setInputDirPath(syncLocalFolder, createDefaultIfNotExist);
}

bool MegaIgnoreManager::isValid(const QString& syncLocalFolder)
{
    const auto ignorePath(syncLocalFolder + QDir::separator() + QString::fromUtf8(MEGA_IGNORE_FILE_NAME));
    QFileInfo ignoreInfo(ignorePath);
    if (ignoreInfo.exists())
    {
        QFile ignoreFile(ignorePath);
        auto canBeReadWrite(ignoreFile.open(QIODevice::ReadWrite));
        if (canBeReadWrite)
        {
            ignoreFile.close();
        }
        return canBeReadWrite;
    }

    // No .megaignore yet: the sync folder itself has to accept the new file.
    return Utilities::isLocalFolderWritable(syncLocalFolder);
}

void MegaIgnoreManager::parseIgnoresFile()
{
    mRules.clear();
    mLowLimitRule.reset();
    mHighLimitRule.reset();
    mIgnoreSymLinkRule.reset();
    mExtensionRules.clear();

    QFile ignore(mMegaIgnoreFile);
    if (ignore.exists())
    {
        if (ignore.open(QIODevice::ReadOnly))
        {
            QTextStream in(&ignore);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            // TODO QT6
            in.setEncoding(QStringConverter::Utf8);
#else
            in.setCodec("UTF-8");
#endif
            while (!in.atEnd())
            {
                QString line = in.readLine();
                if (line.trimmed().isEmpty())
                {
                    continue;
                }
                const bool isCommented(line.startsWith(QLatin1String("#")));
                const auto ruleType = getRuleType(line);
                switch (ruleType)
                {
                    case MegaIgnoreRule::RuleType::SIZERULE:
                    {
                        const static QRegularExpression largeSizeRegEx{ QLatin1String(MegaIgnoreRule::LARGE_SIZE_LEFT_SIDE_REG_EX) };
                        const static QRegularExpression smallSizeRegEx{ QLatin1String(MegaIgnoreRule::SMALL_SIZE_LEFT_SIDE_REG_EX) };
                        if (largeSizeRegEx.match(line).hasMatch())
                        {
                            auto highLimitRule = std::make_shared<MegaIgnoreSizeRule>(line, isCommented);
                            if (!mHighLimitRule || !highLimitRule->isCommented())
                            {
                                mHighLimitRule = highLimitRule;
                            }
                            addRule(highLimitRule);
                        }
                        else if (smallSizeRegEx.match(line).hasMatch())
                        {
                            auto lowLimitRule = std::make_shared<MegaIgnoreSizeRule>(line, isCommented);
                            if (!mLowLimitRule || !lowLimitRule->isCommented())
                            {
                                mLowLimitRule = lowLimitRule;
                            }
                            addRule(lowLimitRule);
                        }
                        break;
                    }
                    case MegaIgnoreRule::RuleType::EXTENSIONRULE:
                    {
                        auto extensionRule(std::make_shared<MegaIgnoreExtensionRule>(line, isCommented));
                        addRule(extensionRule);
                        mExtensionRules.insert(extensionRule->extension(), extensionRule);
                        break;
                    }
                    case MegaIgnoreRule::RuleType::NAMERULE:
                    {
                        std::shared_ptr<MegaIgnoreNameRule> rule = std::make_shared<MegaIgnoreNameRule>(line, isCommented);

                        if (line.compare(QLatin1String(MegaIgnoreRule::IGNORE_SYM_LINK)) == 0)
                        {
                            mIgnoreSymLinkRule = rule;

                            // The ignored symlink rule is a hidden rule: we read and set it, but it
                            // is invisible for the ignoremanager
                            continue;
                        }

                        addRule(rule);

                        break;
                    }
                    default:
                        addRule(std::make_shared<MegaIgnoreInvalidRule>(line, isCommented));
                        break;
                }
            }
            ignore.close();
        }
        std::unique_ptr<char[]> crc(MegaSyncApp->getMegaApi()->getCRC(mMegaIgnoreFile.toUtf8().constData()));
        mIgnoreCRC = QString::fromUtf8(crc.get());
    }

    if (!mLowLimitRule)
    {
        mLowLimitRule = std::make_shared<MegaIgnoreSizeRule>(MegaIgnoreSizeRule::Threshold::LOW);
        addRule(mLowLimitRule);
    }
    if (!mHighLimitRule)
    {
        mHighLimitRule = std::make_shared<MegaIgnoreSizeRule>(MegaIgnoreSizeRule::Threshold::HIGH);
        addRule(mHighLimitRule);
    }
}

std::shared_ptr<MegaIgnoreSizeRule> MegaIgnoreManager::getLowLimitRule() const
{
    return mLowLimitRule;
}

std::shared_ptr<MegaIgnoreSizeRule> MegaIgnoreManager::getHighLimitRule() const
{
    return mHighLimitRule;
}

std::shared_ptr<MegaIgnoreNameRule> MegaIgnoreManager::getIgnoreSymLink() const
{
    return mIgnoreSymLinkRule;
}

QList<std::shared_ptr<MegaIgnoreRule>> MegaIgnoreManager::getAllRules() const
{
    return mRules;
}

std::shared_ptr<MegaIgnoreRule> MegaIgnoreManager::getNameRule(int index) const
{
    if(index>= mNameRules.size())
    {
        return nullptr;
    }
    return mNameRules.at(index);
}

void MegaIgnoreManager::enableAllNameRules(bool enable)
{
    for (auto rule: std::as_const(mNameRules))
    {
        rule->setCommented(!enable);
    }
}

int MegaIgnoreManager::enabledRulesCount()
{
    return static_cast<int>(
        std::count_if(std::begin(mNameRules),
                      std::end(mNameRules),
                      [](std::shared_ptr<MegaIgnoreRule> rule) { return !rule->isCommented(); }));
}

std::shared_ptr<MegaIgnoreRule> MegaIgnoreManager::findRule(const QString& ruleToCompare)
{
    auto finder = [&ruleToCompare](const std::shared_ptr<MegaIgnoreRule>& rule)
    {
        return rule->isEqual(ruleToCompare);
    };
    auto it = std::find_if(mRules.begin(), mRules.end(), finder);
    return (it != mRules.end()) ? *it : nullptr;
}

MegaIgnoreRule::RuleType MegaIgnoreManager::getRuleType(const QString& line)
{
    const auto lineSplitted(line.split(QLatin1String(":")));
    if (lineSplitted.size() < 2)
    {
        return MegaIgnoreRule::RuleType::INVALIDRULE;
    }
    const QString leftSide = lineSplitted[0].trimmed();
    const QString rightSide = lineSplitted.mid(1).join(QLatin1String(":")).trimmed();

    // Check size rule
    static const QRegularExpression sizeRuleLeftSide(QLatin1String(MegaIgnoreRule::SIZE_RULE_LEFT_SIDE_REG_EX), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sizeRuleRightSide(QLatin1String(MegaIgnoreRule::SIZE_RULE_RIGHT_SIDE_REG_EX), QRegularExpression::CaseInsensitiveOption);
    if (sizeRuleLeftSide.match(leftSide).hasMatch() && sizeRuleRightSide.match(rightSide).hasMatch())
    {
        return MegaIgnoreRule::RuleType::SIZERULE;
    }
    // Check if valid left side
    const static  QRegularExpression nonSizeRuleRegularExpression{ QLatin1String(MegaIgnoreRule::NON_SIZE_LEFT_SIDE_REG_EX) };
    if (!nonSizeRuleRegularExpression.match(leftSide).hasMatch())
    {
        return MegaIgnoreRule::RuleType::INVALIDRULE;
    }

    // Check if type rule
    const static QRegularExpression typeRuleRegEx{ QLatin1String(MegaIgnoreRule::RIGHT_SIDE_TYPE_RULE_REG_EX) };
    if (typeRuleRegEx.match(rightSide).hasMatch())
    {
        return MegaIgnoreRule::RuleType::EXTENSIONRULE;
    }
    return MegaIgnoreRule::NAMERULE;
}

QStringList MegaIgnoreManager::getExcludedExtensions() const
{
    QStringList extensions;
    foreach(const auto & rule, mRules)
    {
        if (rule->isValid() && rule->ruleType() == MegaIgnoreRule::RuleType::EXTENSIONRULE)
        {
            auto extensionRule = convert<MegaIgnoreExtensionRule>(rule);
            if (extensionRule)
            {
                extensions.append(extensionRule->extension());
            }
        }
    }
    return extensions;
}

MegaIgnoreManager::ApplyChangesError MegaIgnoreManager::applyChanges(bool updateExtensionRules, const QStringList& updatedExtensions)
{
    ApplyChangesError result(ApplyChangesError::NO_UPDATE_NEEDED);
    QStringList rules;
    bool droppedUnwritableRule(false);
    foreach(auto & rule, mRules)
    {
        if (!rule->isDeleted())
        {
            if (!rule->isValid())
            {
                rule->setCommented(true);
            }
            if (rule->ruleType() == MegaIgnoreRule::RuleType::EXTENSIONRULE && updateExtensionRules)
            {
                continue;
            }
            auto ruleAsText(rule->getModifiedRule());
            if (!ruleAsText.isEmpty())
            {
                // The rules are joined with "\n", so a rule spanning more than one line would
                // become several. addNameRule()/addExtensionRule() already reject those patterns;
                // this keeps the invariant a property of the writer rather than of its callers.
                //
                // A rule read from the file (the only ones with an original text) is held to the
                // narrower test: a line that arrived with a terminator inside it is not written
                // back, so the file loses it as soon as it is rewritten, while a line carrying
                // any other control character is preserved instead of silently disappearing.
                // That drop is also not an error for the caller: the line is not the rule it
                // asked to write, and reporting it would turn one corrupt line into a failed
                // resolution for every issue in the sync.
                //
                // Neither drop logs the rule: it carries control characters, and the log is read
                // in terminals.
                const auto readFromFile(!rule->originalRule().isEmpty());
                if (readFromFile)
                {
                    if (MegaIgnoreRule::spansMultipleLines(ruleAsText))
                    {
                        mega::MegaApi::log(
                            mega::MegaApi::LOG_LEVEL_WARNING,
                            QString::fromUtf8("Dropped a .megaignore line spanning several lines")
                                .toUtf8()
                                .constData());
                        continue;
                    }
                }
                else if (!MegaIgnoreRule::isPatternWritable(ruleAsText))
                {
                    mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_WARNING,
                                       QString::fromUtf8("Dropped a .megaignore rule that cannot "
                                                         "be written on a single line")
                                           .toUtf8()
                                           .constData());
                    droppedUnwritableRule = true;
                    continue;
                }
                rules.append(ruleAsText);
            }
        }

        if (rule->isDirty() || rule->isDeleted())
        {
            result = ApplyChangesError::OK;
        }
    }

    if (mIgnoreSymLinkRule)
    {
        auto ruleAsText(mIgnoreSymLinkRule->getModifiedRule());
        if (!ruleAsText.isEmpty())
        {
            rules.append(ruleAsText);
            result = ApplyChangesError::OK;
        }
    }

    if (updateExtensionRules)
    {
        result = ApplyChangesError::OK;

        for (const auto& extension : updatedExtensions)
        {
            auto trimmedExtension = extension.trimmed();

            while(trimmedExtension.startsWith(QLatin1String(".")))
            {
                trimmedExtension.remove(0,1);
            }

            // These rules are built here rather than through addExtensionRule(), so they need the
            // same check: the extension is what the rule is written from, in either branch below.
            if (!MegaIgnoreRule::isPatternWritable(trimmedExtension))
            {
                mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_WARNING,
                                   QString::fromUtf8("Dropped a .megaignore extension rule that "
                                                     "cannot be written on a single line")
                                       .toUtf8()
                                       .constData());
                droppedUnwritableRule = true;
                continue;
            }

            if (mExtensionRules.contains(trimmedExtension))
            {
                rules.append(mExtensionRules.value(trimmedExtension)->getModifiedRule());
            }
            else if(!trimmedExtension.isEmpty())
            {
                const MegaIgnoreExtensionRule extensionRule(MegaIgnoreNameRule::Class::EXCLUDE, trimmedExtension);
                rules.append(extensionRule.getModifiedRule());
            }
        }
    }
    if (result == ApplyChangesError::OK)
    {
        // Rewriting an existing file keeps its attributes, but one created here has to be
        // hidden like the ones the SDK writes.
        const bool createsFile(!QFile::exists(mOutputMegaIgnoreFile));
        QFile ignore(mOutputMegaIgnoreFile);

        if (ignore.open(QIODevice::WriteOnly))
        {
            QTextStream out(&ignore);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            // TODO QT6
            out.setEncoding(QStringConverter::Utf8);
#else
            out.setCodec("UTF-8");
#endif
            out << rules.join(QLatin1String("\n"));

            ignore.close();

            // The rules are already written, so a failure here is not an error for the caller
            if (createsFile && !mHiddenApplier(mOutputMegaIgnoreFile))
            {
                mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_WARNING,
                                   QString::fromUtf8("Created %1 but it could not be hidden")
                                       .arg(mOutputMegaIgnoreFile)
                                       .toUtf8()
                                       .constData());
            }
        }
        else
        {
            result = ApplyChangesError::NO_WRITE_PERMISSION;
        }
    }

    if (droppedUnwritableRule && result < ApplyChangesError::NO_WRITE_PERMISSION)
    {
        result = ApplyChangesError::UNSUPPORTED_PATTERN;
    }

    return result;
}

std::shared_ptr<MegaIgnoreNameRule> MegaIgnoreManager::addIgnoreSymLinksRule()
{
    if (!mIgnoreSymLinkRule)
    {
        mIgnoreSymLinkRule =
            std::make_shared<MegaIgnoreNameRule>(QLatin1String("*"),
                                                 MegaIgnoreNameRule::Class::EXCLUDE,
                                                 MegaIgnoreNameRule::Target::s);
    }
    else if (mIgnoreSymLinkRule->isCommented())
    {
        mIgnoreSymLinkRule->setCommented(false);
    }

    return mIgnoreSymLinkRule;
}

std::shared_ptr<MegaIgnoreNameRule>
    MegaIgnoreManager::addNameRule(MegaIgnoreNameRule::Class classType,
                                   QString pattern,
                                   MegaIgnoreNameRule::Target targetType,
                                   MegaIgnoreNameRule::Type type,
                                   MegaIgnoreNameRule::WildCardType wildCard)
{
    if (!MegaIgnoreRule::isPatternWritable(pattern))
    {
        // The pattern itself is not logged: it carries control characters, and the log is read
        // in terminals.
        mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_WARNING,
                           QString::fromUtf8("Rejected .megaignore name rule: the pattern "
                                             "contains control characters (%1 chars)")
                               .arg(pattern.size())
                               .toUtf8()
                               .constData());
        return nullptr;
    }

    MegaIgnoreNameRule::Strategy strategy(mIsCaseSensitive ? MegaIgnoreNameRule::Strategy::G :
                                                             MegaIgnoreNameRule::Strategy::NONE);
    auto rule = std::make_shared<MegaIgnoreNameRule>(pattern,
                                                     classType,
                                                     targetType,
                                                     type,
                                                     strategy,
                                                     wildCard);
    updateNameRuleStrategyAcordingToCaseSensitive(rule);
    addRule(rule);
    return rule;
}

void MegaIgnoreManager::updateNameRuleStrategyAcordingToCaseSensitive(
    std::shared_ptr<MegaIgnoreNameRule> rule)
{
    if (rule->getStrategy() == MegaIgnoreNameRule::Strategy::NONE)
    {
        // If the OS is case insensitive, the SDK uses a "g" strategy when the strategy field is
        // empty (Strategy::NONE) That´s why we use "G" when we detect that the OS is case
        // sensitive, to use the same strategy as the SDK but case sensitive
        MegaIgnoreNameRule::Strategy strategy(mIsCaseSensitive == Qt::CaseSensitive ?
                                                  MegaIgnoreNameRule::Strategy::G :
                                                  MegaIgnoreNameRule::Strategy::NONE);
        rule->setStrategy(strategy);
    }
}

std::shared_ptr<MegaIgnoreExtensionRule> MegaIgnoreManager::addExtensionRule(MegaIgnoreNameRule::Class classType, const QString& pattern)
{
    if (!MegaIgnoreRule::isPatternWritable(pattern))
    {
        mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_WARNING,
                           QString::fromUtf8("Rejected .megaignore extension rule: the pattern "
                                             "contains control characters")
                               .toUtf8()
                               .constData());
        return nullptr;
    }

    auto rule = std::make_shared<MegaIgnoreExtensionRule>(classType, pattern);
    addRule(rule);
    return rule;
}

void MegaIgnoreManager::setOutputIgnorePath(const QString& outputPath)
{
    mOutputMegaIgnoreFile = outputPath;
}

void MegaIgnoreManager::setDefaultIgnorePath(const QString& defaultPath)
{
    mDefaultMegaIgnoreFile = defaultPath;
}

void MegaIgnoreManager::setHiddenApplier(std::function<bool(const QString&)> applier)
{
    // restoreDefaults() calls mHiddenApplier unconditionally; an empty std::function
    // would throw std::bad_function_call there instead of just reporting failure.
    if (applier)
    {
        mHiddenApplier = std::move(applier);
    }
    else
    {
        mHiddenApplier = &MegaIgnoreManager::applyRealHiddenAttribute;
    }
}

bool MegaIgnoreManager::applyRealHiddenAttribute(const QString& path)
{
    return Platform::getInstance()->setHidden(path);
}

void MegaIgnoreManager::setInputDirPath(const QString& inputDirPath, bool createDefaultIfNotExist)
{
    const auto ignorePath(inputDirPath + QDir::separator() + QString::fromUtf8(MEGA_IGNORE_FILE_NAME));
    mOutputMegaIgnoreFile = ignorePath;
    mMegaIgnoreFile = ignorePath;
    if (createDefaultIfNotExist && !QFile::exists(ignorePath))
    {
        mMegaIgnoreFile = Preferences::instance()->getDataPath() + QDir::separator() + QString::fromUtf8(MEGA_IGNORE_DEFAULT_FILE_NAME);
    }
    parseIgnoresFile();

    // Used for the name rules strategy
    mIsCaseSensitive = Utilities::isCaseSensitive(inputDirPath);
}

bool MegaIgnoreManager::hasChanged() const
{
    std::unique_ptr<char[]> crc(MegaSyncApp->getMegaApi()->getCRC(mMegaIgnoreFile.toUtf8().constData()));
    auto IgnoreCRC = QString::fromUtf8(crc.get());
    return mIgnoreCRC.compare(IgnoreCRC) != 0;
}

int MegaIgnoreManager::getNameRulesCount() const
{
    return static_cast<int>(mNameRules.size());
}

void MegaIgnoreManager::removeRule(std::shared_ptr<MegaIgnoreRule> rule)
{

    if (auto extenstionRule = std::dynamic_pointer_cast<MegaIgnoreExtensionRule>(rule))
    {

        mExtensionRules.remove(extenstionRule->extension());
    }
    if(rule->ruleType() == MegaIgnoreNameRule::NAMERULE || rule->ruleType() == MegaIgnoreNameRule::EXTENSIONRULE)
    {
        auto it = std::find_if(mNameRules.begin(),
                               mNameRules.end(),
                               [&](const std::shared_ptr<MegaIgnoreRule> &listRule) {
                                   return listRule.get() == rule.get(); // Compare memory addresses
                               });

        if (it != mNameRules.end()) {
            // Remove the shared_ptr from the list
            mNameRules.erase(it);
        }
    }
    rule->setDeleted(true);
}

QString MegaIgnoreManager::getDefaultFilePath() const
{
    if (!mDefaultMegaIgnoreFile.isEmpty())
    {
        return mDefaultMegaIgnoreFile;
    }

    return Preferences::instance()->getDataPath() + QDir::separator() +
           QString::fromUtf8(MEGA_IGNORE_DEFAULT_FILE_NAME);
}

QStringList MegaIgnoreManager::readTrimmedLines(const QString& filePath)
{
    QStringList lines;
    QFile file(filePath);
    if (file.open(QIODevice::ReadOnly))
    {
        QTextStream in(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        // TODO QT6
        in.setEncoding(QStringConverter::Utf8);
#else
        in.setCodec("UTF-8");
#endif
        while (!in.atEnd())
        {
            const QString line = in.readLine().trimmed();
            if (!line.isEmpty())
            {
                lines.append(line);
            }
        }
    }
    return lines;
}

bool MegaIgnoreManager::isDefault() const
{
    // Compare the in-memory rules (including pending, not yet applied changes)
    // against the default file, so the check reacts to edits before they are saved
    QStringList currentRules;
    foreach(const auto& rule, mRules)
    {
        if (rule->isDeleted())
        {
            continue;
        }
        const auto ruleAsText(rule->getModifiedRule().trimmed());
        if (!ruleAsText.isEmpty())
        {
            currentRules.append(ruleAsText);
        }
    }
    if (mIgnoreSymLinkRule)
    {
        const auto symLinkRuleAsText(mIgnoreSymLinkRule->getModifiedRule().trimmed());
        if (!symLinkRuleAsText.isEmpty())
        {
            currentRules.append(symLinkRuleAsText);
        }
    }

    auto defaultRules = readTrimmedLines(getDefaultFilePath());

    // Sorted comparison: parsing extracts the symlink rule from its original
    // position, so the reconstructed order may not match the file order
    currentRules.sort();
    defaultRules.sort();
    return currentRules == defaultRules;
}

bool MegaIgnoreManager::hasDefaultFile() const
{
    return QFile::exists(getDefaultFilePath());
}

MegaIgnoreManager::RestoreDefaultsResult MegaIgnoreManager::restoreDefaults()
{
    QFile defaultFile(getDefaultFilePath());
    if (!defaultFile.exists())
    {
        // There's no .megaignore.default to copy from (the SDK only writes it the first
        // time a sync without a pre-existing .megaignore is enabled, see
        // Syncs::confirmOrCreateDefaultMegaignore). Removing the current .megaignore makes
        // the SDK treat this the same way, but only the next time it re-checks for one on a
        // transition into RUNSTATE_RUNNING - the caller is responsible for forcing that.
        // QFile::remove() returns false when there's nothing to remove, but that's already
        // the desired end state, not a failure.
        if (QFile::exists(mOutputMegaIgnoreFile) && !QFile::remove(mOutputMegaIgnoreFile))
        {
            mega::MegaApi::log(
                mega::MegaApi::LOG_LEVEL_ERROR,
                QString::fromUtf8("Failed to restore default exclusions, %1 could not be removed")
                    .arg(mOutputMegaIgnoreFile)
                    .toUtf8()
                    .constData());
            return RestoreDefaultsResult::Failed;
        }
        return RestoreDefaultsResult::RemovedPendingSdkRegeneration;
    }

    QSaveFile outputFile(mOutputMegaIgnoreFile);

    if (!defaultFile.open(QIODevice::ReadOnly) || !outputFile.open(QIODevice::WriteOnly))
    {
        mega::MegaApi::log(
            mega::MegaApi::LOG_LEVEL_ERROR,
            QString::fromUtf8("Failed to restore default exclusions, %1 could not be written")
                .arg(mOutputMegaIgnoreFile)
                .toUtf8()
                .constData());
        return RestoreDefaultsResult::Failed;
    }

    const QByteArray defaultRules(defaultFile.readAll());
    if (defaultFile.error() != QFileDevice::NoError ||
        outputFile.write(defaultRules) != defaultRules.size() || !outputFile.commit())
    {
        mega::MegaApi::log(
            mega::MegaApi::LOG_LEVEL_ERROR,
            QString::fromUtf8("Failed to restore default exclusions, %1 could not be written")
                .arg(mOutputMegaIgnoreFile)
                .toUtf8()
                .constData());
        return RestoreDefaultsResult::Failed;
    }

    // QSaveFile atomically replaces the previous file but does not preserve its
    // attributes, so reapply the Hidden attribute used by the SDK.
    if (!mHiddenApplier(mOutputMegaIgnoreFile))
    {
        mega::MegaApi::log(
            mega::MegaApi::LOG_LEVEL_WARNING,
            QString::fromUtf8("Restored default exclusions but %1 could not be hidden")
                .arg(mOutputMegaIgnoreFile)
                .toUtf8()
                .constData());
        return RestoreDefaultsResult::RestoredButNotHidden;
    }

    return RestoreDefaultsResult::Restored;
}
