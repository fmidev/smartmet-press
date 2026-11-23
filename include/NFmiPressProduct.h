// ======================================================================
/*!
 * \file
 * \brief Interface of class NFmiPressProduct
 */
// ======================================================================
/*!
 * \class NFmiPressProduct
 *
 * Tämä on lehtisääohjelman pääluokka. Segmentit (NFmiPressParam)
 * ja monet muut oliot ovat tämän jäseniä. Määrittelytiedoston
 * lukeminen ja eps-tiedoston kirjoitus aloitetaan täältä
 * kontrollin siirtyessä jäsenille mahd. useammankin tason kautta.
 * Yleiset asiat kuten pohjat, tiedostonimet, data hoidetaan
 * täällä (Windowsin ympäristömuuttujat luetaan). Määrittelytiedosto
 * preprosessoidaan ennen käsittelyä (kommentit pois, includet mukaan,
 * direktiivikäsittely). Managerikäytössä löytyy metodit erilaisiin
 * (pikku) muutoksiin.
 *
 */
// ======================================================================

#ifndef NFMIPRESSPRODUCT_H
#define NFMIPRESSPRODUCT_H

// namespace fs = std::filesystem;
// using namespace boost;
// namespace boost

// press
#include "NFmiCmykColorBag.h"
#include "NFmiHyphenationString.h"
#include "NFmiNamedQueryData.h"
#include "NFmiPressArea.h"
#include "NFmiPressImage.h"
#include "NFmiPressParam.h"
#include "NFmiPressSameSymbols.h"
#include "NFmiPressStationText.h"
#include "NFmiPressTimeDescription.h"
#include "NFmiRectScale.h"
#include "NFmiValueCorrection.h"
// newbase
#include "NFmiFileString.h"
#include "NFmiVoidPtrList.h"
// system
#include <locale>
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <utility>
#include <vector>

class NFmiLocationFinder;
class NFmiNameDay;
class NFmiFastQueryInfo;

//! Undocumented
enum NFmiPressProductObjects
{
  dProduct = 20,
  dEncoding,
  dOutDir,
  dMapFile,
  dDataFile,
  dYearDataFile,
  dNewestDataFile,
  dDataFileTimeStamp,
  dMandatoryDataFile,
  dMapIsReduced,
  dPlottingView,
  dMapDefSize,
  dClippingRectangle,
  dBoundingBorder,
  dUniBoundingBorder,
  dSubViews,
  dMargin,
  dGap,
  dPressParam,
  dSymbolPlaces,
  dPalette,
  dSubImage = 1020,
  dPageSize,
  dDate,
  dProductWithTimeStamp,
  dProductWithPressTimeStamp,

  dProductWithDataTimeStamp,
  dTimeStampFormat,
  dProductSizeFactor,
  dProductPlaceMove,
  dRelativeHours,
  dChangeScandinavian = 2020,
  dNameDay,
  dProductNameFormat,
  dProductNameTimeFormat,
  dSecondProductNameTimeFormat,

  dOutputMode,
  dNumberAddingToName,
  dMagicSavePath,
  dMapArea,
  dMakeElementsAfterSegments,
  dMaskFile = 3020,
  dWeekdayDir,
  dAllDataFilesCritical,
  dDataFilesNotCritical,
  dCVversion
};

//! Undocumented
struct FmiElementStatus
{
  bool symbol;
  bool number;
  bool text;
};
/*
struct FmiSubstituteMappingValue
{
  float oldValue;
  float newValue;
};
*/

//! Undocumented
class NFmiPressProduct : public NFmiPressTimeDescription
{
  friend class NFmiDaliWriter;  // qdpress -J converter reads the parsed object

 public:
  ~NFmiPressProduct() override;
  NFmiPressProduct();
  NFmiPressProduct(const NFmiPressProduct&) = delete;
  NFmiPressProduct& operator=(const NFmiPressProduct&) = delete;

  bool WritePS(FmiPressOutputMode /*theGivenOutput*/ = kPostScript);

  void ReadPalette();
  virtual bool ReadDescriptionFile(NFmiString inputFileName);
  bool ReadDescription(NFmiString& retString) override;
  int ConvertDefText(NFmiString& object) override;
  bool SetSegmentData(const NFmiString& theDataName);
  bool PreProcessProduct(std::ifstream& origInput, std::ofstream& output);
  bool SetAllLanguages(FmiLanguage theLanguage);
  NFmiStationPoint FirstParamLocation();
  NFmiQueryData* DataByName(const NFmiString& givenName, bool& isYearData);
  NFmiQueryData* FirstData();
  NFmiNamedQueryData* FirstNamedData();
  NFmiString FirstDataName();
  NFmiString FirstSegmentName();
  bool SetMaskNumber(unsigned long theNumber, FmiEnumSpace theEnumSpace);
  bool SetFirstStation(const NFmiLocation& theLocation);
  bool SetStationRename(const NFmiRenaming& theRename);
  bool SetImagePreNames(const NFmiLocation& theLocation);
  bool SetProductName(const NFmiString& theName);
  bool SetProductNameFormat(const NFmiString& theName);
  bool SetLogFile(bool OnOff);
  bool ReadData();
  bool DefinePar(const NFmiString& theString);
  bool ReplacePar(NFmiString& theString);
  bool ReadNameToLonLatList();
  bool FindLonLatFromList(const NFmiString& theStationName, NFmiPoint& theLonLat);
  unsigned long FindWmoFromList(const NFmiString& theStationName);
  bool Close();
  NFmiString GetInFileName() const;
  bool SetAllTimes(const NFmiMetTime& theTime);
  void ActivateNumberToName(long theStartNumber);
  void DeActivateNumberToName();
  bool SetFirstObjectActivity(bool theActivity);
  bool ChangeFirstPossibleObject(bool toNewActivity);
  bool SetFirstSegmentActivity(bool theActivity);
  void PutInStorage(float value, int queueNum = 1);
  float UseFromStorage(int queueNum = 1, bool errorReport = true);
  bool GetElementsAfterSegments() const;
  bool ReadSeasonsStatus();
  bool SetSegmentTimeStatus(int theSegmentNum, bool theStatus);
  bool GetSegmentTimeStatus(int theSegmentNum) const;
  void SetSupplementMode(bool theMode);
  bool GetSupplementMode() const;
  bool AddSubstituteMappingValue(float theOldValue, float theNewValue);
  NFmiString CutOffString(const NFmiString& theString, int toMaxChars) const;

  // Converter (qdpress -J) support: positions of the top level keywords in the preprocessed
  // definition, recorded while parsing. Recording is off unless enabled, and it does not change
  // the parsing.
  struct BlockEvent
  {
    int keyword = 0;          // the top level ConvertDefText value
    std::string token;        // the keyword as written
    long long offset = -1;    // stream position right after the keyword (-1 = end of file)
    std::size_t objects = 0;  // sizes of itsObjects, itsParams and itsSameSymbols at that time
    std::size_t params = 0;
    std::size_t sameSymbols = 0;
  };
  void RecordBlocks(bool theFlag) { fRecordBlocks = theFlag; }
  const std::vector<BlockEvent>& GetBlockEvents() const { return itsBlockEvents; }
  const std::string& GetPreprocessedFileName() const { return itsPreprocessedFileName; }

 protected:
  void StepMap();
  void Scale();

 private:
  void SetEncoding(std::string theEncoding);
  bool ReadQueryData(NFmiQueryData* theQD, char* fileName);
  bool ConstructOutFileName();
  bool WriteScalingObjects(bool doPreSegments, FmiPressOutputMode theOutput);
  bool WriteSameSymbols(bool doPreSegments, FmiPressOutputMode theOutput);
  bool WriteMetaInit();
  void RecordBlockEvent();

 public:
  NFmiLocationFinder* itsNameToLonLat;
  std::queue<float> itsFloatQueue;
  std::queue<float> itsFloatQueue2;
  NFmiVoidPtrList itsObjects;  // osakuvat voivat tuoda rekursiivisesti lisäkuvia
  bool IsSummerWeather(const NFmiString& theCountryPart);
  std::vector<bool> itsSegmentDoneTimes;
  void SetNameDay(NFmiNameDay* nameDay, FmiLanguage /*theLanguage*/ = kFinnish);
  NFmiNameDay* GetNameDay(FmiLanguage /*theLanguage*/ = kFinnish) const;
  NFmiArea* itsMainArea;  // jonkun PressArean pressProduktissa tai Paramissa, joka omistaa

  bool LastSymbolStatus() const;
  bool LastNumberStatus() const;
  bool LastTextStatus() const;
  void SetLastSymbolStatus(bool theBool);
  void SetLastNumberStatus(bool theBool);
  void SetLastTextStatus(bool theBool);
  std::map<float, float> itsSubstituteMappingValues;
  FmiPageSize GetPageSize() const;
  NFmiValueCorrection* GetTempCorrection() const;

 private:
  bool fMakeElementsAfterSegments;
  NFmiNameDay* itsNameDayFi;
  NFmiNameDay* itsNameDaySw;
  bool fChangeScandinavian;
  bool fDataRead = false;
  FmiPageSize itsPageSize;
  NFmiString itsPaletteName;
  NFmiCmykColorBag* itsPalette;
  NFmiString itsPath;
  NFmiVoidPtrList itsEpsFileNames;
  NFmiString itsDataFileName;
  NFmiString itsMaskFileName;
  NFmiString itsMagicSavePath;
  NFmiString itsOutDir;
  NFmiHyphenationString itsProductNameFormat;
  bool fTimeStamp = false;
  bool fDataTimeStamp = false;
  NFmiFileString itsOutFile;
  NFmiString itsOutFileName;
  std::ofstream outFile;
  NFmiString itsInFileName;
  bool fMapIsEps = false;
  double itsMapGap = 0.0;
  double itsMargin = 0.0;
  FmiCounter itsNumberOfMaps = 0;
  FmiCounter itsCurrentMap = 0;
  NFmiRectScale itsScale;
  NFmiRect itsPlottingRect;
  NFmiRect itsClippingRect;
  NFmiRect itsBoundingBorder;
  NFmiFastQueryInfo* itsCurrentDataIter;
  std::shared_ptr<NFmiSuperSmartInfo> itsMaskIter;
  NFmiVoidPtrList itsDatas;
  NFmiVoidPtrList itsParams;
  NFmiVoidPtrList itsSameSymbols;
  NFmiString itsLogFileName;
  unsigned long itsNameTimeFormat;
  unsigned long itsSecondNameTimeFormat;
  FmiPressOutputMode itsOutputMode{};
  long itsCurrentNumberToName;
  unsigned long itsNumOfWritePS;
  NFmiPressArea itsArea;
  bool fNewestDataMode;
  bool fSupplementMode;
  FmiElementStatus itsLastElementStatus{};
  NFmiValueCorrection* itsTempCorrection;
  bool fRecordBlocks = false;
  std::vector<BlockEvent> itsBlockEvents;
  std::string itsPreprocessedFileName;
};  // class NFmiPressProduct

// ----------------------------------------------------------------------
/*!
 * Sets the encoding of the parameter in case it is needed as text
 *
 * \param theEncoding The given encoding
 */
// ----------------------------------------------------------------------
inline void NFmiPressProduct::SetEncoding(std::string theEncoding)
{
  itsEnvironment.SetEncoding(std::move(theEncoding));
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiValueCorrection* NFmiPressProduct::GetTempCorrection() const
{
  return itsTempCorrection;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline FmiPageSize NFmiPressProduct::GetPageSize() const
{
  return itsPageSize;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::SetLastSymbolStatus(bool theBool)
{
  itsLastElementStatus.symbol = theBool;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::SetLastNumberStatus(bool theBool)
{
  itsLastElementStatus.number = theBool;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::SetLastTextStatus(bool theBool)
{
  itsLastElementStatus.text = theBool;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressProduct::LastSymbolStatus() const
{
  return itsLastElementStatus.symbol;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressProduct::LastNumberStatus() const
{
  return itsLastElementStatus.number;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressProduct::LastTextStatus() const
{
  return itsLastElementStatus.text;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::SetSupplementMode(bool theMode)
{
  fSupplementMode = theMode;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressProduct::GetSupplementMode() const
{
  return fSupplementMode;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressProduct::GetElementsAfterSegments() const
{
  return fMakeElementsAfterSegments;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiNameDay* NFmiPressProduct::GetNameDay(FmiLanguage theLanguage) const
{
  if (theLanguage == kFinnish)
    return itsNameDayFi;
  return itsNameDaySw;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::SetNameDay(NFmiNameDay* nameDay, FmiLanguage theLanguage)
{
  if (theLanguage == kFinnish)
    itsNameDayFi = nameDay;
  else
    itsNameDaySw = nameDay;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiString NFmiPressProduct::GetInFileName() const
{
  return itsInFileName;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theStartNumber Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::ActivateNumberToName(long theStartNumber)
{
  itsCurrentNumberToName = theStartNumber;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressProduct::DeActivateNumberToName()
{
  itsCurrentNumberToName = kLongMissing;
}

#endif  // NFMIPRESSPRODUCT_H

// ======================================================================
