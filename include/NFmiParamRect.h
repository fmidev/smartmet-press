// ======================================================================
/*!
 * \file
 * \brief Interface of class NFmiParamRect
 */
// ======================================================================
/*!
 * \class NFmiParamRect
 *
 * T‰m‰ on perusluokka datariippuvien ps-olioiden tuottamiselle.
 * S‰‰symboli- numeroluokat perit‰‰n t‰st‰. T‰m‰n luokan valmistumisen
 * j‰lkeen on osittain rinnakkainen luokkahierarkia l‰htenyt kehittym‰‰n
 * (jossa NFmiPressScaling keskeinen). Ps-koodin kirjoittaminen
 * tapahtuu t‰ss‰ erillisill‰ extern-funktioilla kun taas NFmiPressScaling
 * on peritty asiaa hoitavasta NFmiPsWriting-luokasta.
 * M‰‰rittelytiedoston lukeminen sent‰‰n periytyy yhteisest‰ emosta.
 * NFmiRect:st‰ periytymisell‰ on hoidettu skaala-asioita.
 *
 */
// ======================================================================

#ifndef NFMIPARAMRECT_H
#define NFMIPARAMRECT_H

// press
#include "NFmiCopyFile.h"
#include "NFmiMultiParamMapping.h"
#include "NFmiPressTimeDescription.h"
#include "NFmiPsWriting.h"
#include "NFmiRect.h"
#include "NFmiRectScale.h"
// newbase
#include "NFmiDataIdent.h"
#include "NFmiSuperSmartInfo.h"
// system
#include <vector>

class NFmiPressParam;
class NFmiPressProduct;

//! Undocumented
enum NFmiParamRectObjects
{
  dRelPlace = 60,
  dPlaceMove,
  dParam,
  dValueFactor,
  dIntegrationPeriod,
  dMaximum,
  dMinimum,
  dMean,
  dWeightedMean,
  dSum,

  dLevel = 1060,
  dYearPeriod,
  dWindCill,
  dDegreeDays,
  dFahrenheit,
  dAreaMaximum,
  dAreaMinimum,
  dAreaMean,
  dAreaSum,
  dAreaUnion,

  dPutInStorage = 5060,
  dUseFromStorage,
  dUseFromStorageInFrontOf,
  dProbability,
  dAllowMissing,
  dUseFromStorageCond,
  dStorageQueue,
  dAcceptanceInterval,
  dInterval2Number,
  dRandomInterval,
  dRandomModifying = 6060,
  dEquiDistanceMarking,
  dEquiDistanceJust,
  dStationTableActive,
  dFromMeanWindToMax,
  dRounding,
  dSupplementForMissing,
  dMissingValueString,
  dPlaceMoveAlternating,
  dTempNotMean,
  dRotatingAngle = 7060,
  dExtremePlotting,
  dTempMaxCorrection,
  dTempMinCorrection,
  dUseBackupTime,
  dIsMoonPhase
};

//! Undocumented
struct FmiIntegrationPeriod
{
  unsigned long period;
  float startWeight;
  float centreWeight;
  float endWeight;
};

//! Undocumented
enum FmiModifier
{
  kNoneModifier,
  kMinimum,
  kMaximum,
  kMean,
  kWeightedMean,
  kSum,
  kUnion
};

//! Undocumented
enum FmiPressValueOption
{
  kNoneValueOption,
  kFahrenheit,
  kDegreeDays
};

//! Undocumented
class NFmiParamRect : public NFmiRect, public NFmiPressTimeDescription
{
  friend class NFmiDaliWriter;  // qdpress -J converter reads the parsed object

 public:
  ~NFmiParamRect() override;

  NFmiParamRect();
  NFmiParamRect(const NFmiParamRect& theRect);
  NFmiParamRect(const NFmiDataIdent& theParam,
                const NFmiRect& theRect,
                std::ofstream* theLogFile,
                unsigned short theMaxLoopNum);
  NFmiParamRect& operator=(const NFmiParamRect&) = default;

  virtual NFmiParamRect* Clone() const = 0;

  virtual bool WritePS(const NFmiRect& AbsoluteRectOfSymbolGroup,
                       NFmiFastQueryInfo* theQueryInfo,
                       std::ofstream& theDestinationFile,
                       FmiPressOutputMode theOutput) = 0;

  int NumOfMappingParams();
  NFmiDataIdent GetDataIdent() const;

  bool SetPressParam(NFmiPressParam* pressParam);
  virtual bool Set(NFmiDataIdent theParam, NFmiRect theRect);
  bool SetIdent(const NFmiDataIdent& theParam);
  bool SetRect(const NFmiRect& theRect);
  long NumOfMissing() const;
  void InitMissing();
  int ConvertDefText(NFmiString& object) override;

  bool IsNewScaling() const;
  void SetNewScaling(bool newScaling);
  virtual void SetLanguage(FmiLanguage language);
  bool UpdateModifierTimes();
  unsigned long GetOrder() const;
  void SetOrder(unsigned long theOrder);
  void SetMaxCorrection();
  void SetMinCorrection();
  void SetIdentPar(unsigned long theIdentPar);
  unsigned long GetIdentPar() const;
  unsigned long GetPrimaryDataNum() const;
  void SetAlternatingSizeFactor(float theFactor);

 protected:
  bool SetRelModifierTimes(long startRelHour, long endRelHour);
  long RelativeHour() const;
  bool SetRelativeHour(NFmiFastQueryInfo* data, const NFmiString& calledFrom);
  NFmiMetTime CalculatePeriodTime(long theHour);
  bool SetStationLocalTime(NFmiFastQueryInfo* theQI);
  virtual FmiInterpolationMethod InterpolationMethod(NFmiFastQueryInfo* theQueryInfo);
  bool ReadCurrentValueArray(NFmiFastQueryInfo* theQueryInfo);
  bool ReadCurrentValue(NFmiFastQueryInfo* theQueryInfo, float& value, bool localTimeSet = false);
  void LogFirstStationTime(NFmiFastQueryInfo* theQueryInfo);
  bool FloatValue(NFmiFastQueryInfo* theQueryInfo, float& value);
  NFmiPressProduct* GetPressProduct() const;
  virtual bool PointOnParam(NFmiFastQueryInfo* theQI, NFmiParam* theParam);
  virtual bool PointOnMultiParam(NFmiFastQueryInfo* theQI, short theNum);
  virtual bool PointOnLevel(NFmiFastQueryInfo* theQI);
  bool ReadRemaining() override;
  float SunElevation(NFmiFastQueryInfo* theQueryInfo);
  float GetRandomInterval() const { return itsRandomInterval; }
  bool IsRandom() const { return GetRandomInterval() > .00001f; }
  bool IsEquiDistanceMode() const;
  bool IsEquiDistanceAndCorrMode() const;
  bool ActiveStationIndex(int currentInd) const;  // vain TimeParamRect toistaiseksi
  bool CompleteMultiMapping();
  bool IsMaxMinPlotting() const;
  bool IsMissingLonLat();
  bool IsMoonPhase() const;
  void SetMoonPhase();
  bool IsDayNightString(const NFmiString& theSymbolName) const;
  float GetAlternatingSizeFactor() const;

 private:
  int WaWa2PresentWeather(int value, NFmiFastQueryInfo* theData);
  int PreWeaWithPrecForm(int value, NFmiFastQueryInfo* theData);
  bool Randomize(float& theValue, float theInterval, float theMin, float theMax) const;
  bool RandomizeRelatively(float& theValue, float theInterval, float theMin, float theMax) const;
  bool RandomModify(float& theValue, unsigned long theParIdent) const;
  void JustifyConturPlace(NFmiFastQueryInfo* theQueryInfo, float& value);

 protected:
  bool fModifierUsed;
  float itsInterval2NumberMin;
  float itsInterval2NumberMax{};
  float itsInterval2NumberValue{};
  float itsValueIntervalMin;
  float itsValueIntervalMax{};
  bool fAllowMissing;
  bool fUseFromStorage;
  bool fUseFromStorageInFrontOf;
  bool fUseFromStorageConditionally;
  bool fPutInStorage;
  int itsStorageQueue = 0;
  bool fIsProbability;
  NFmiLevel itsLevel;
  NFmiMetTime itsCurrentSegmentTime;
  NFmiMetTime itsCurrentTime;
  unsigned long itsCurrentMultiParNum{};
  unsigned long itsCombinedIdent{};
  unsigned long itsCurrentPar = 0;
  unsigned long itsRealPar;
  float itsCurrentParamValue{};
  double itsValueFactor;
  NFmiRect itsRelRect;  // Suhteellisen alueen muutokset ker‰t‰‰n t‰h‰n
  bool fNewScaling{};
  bool fParamErrorReported;
  bool fLevelErrorReported;
  bool fTimeErrorReported;
  long itsNumOfMissing;
  NFmiPressParam* itsPressParam{};
  FmiIntegrationPeriod itsIntegrationPeriod{};

  // yhteinen symbolille ja letterille vaikka tav mappi ilmeisesti erikseen
  NFmiMultiParamMapping* itsMultiMapping;

  std::vector<float> itsCurrentParamArray;
  FmiParameterName* itsMultiParams;
  long itsFirstExtremRelHour = 0;
  long itsLastExtremRelHour{};
  long itsFirstExtremHour{};
  long itsLastExtremHour{};
  long itsFirstExtremYear;
  long itsLastExtremYear{};
  FmiModifier itsModifier;
  FmiModifier itsAreaModifier;
  FmiPressValueOption itsValueOption;
  NFmiPsWriting itsPsWriting;
  unsigned long itsIdentPar;
  float itsRandomInterval;
  bool fRandomModifying;
  float itsEquiDistance;
  float itsEquiDistanceHalfInterval;
  float itsEquiRadius;
  bool fMarkingValue;
  unsigned long itsSymbolGroupOrder;
  FmiLoopActivity itsStationLoopActivity{};
  bool fMeanWindToMax;
  long itsRoundingNumber;
  bool fSupplementForMissing;
  NFmiString* itsMissingString;
  NFmiPoint itsAlternating;
  bool fTempNotMean;
  float itsRotatingAngle;
  NFmiPoint itsCorrPoint;
  NFmiString itsMaxText;
  NFmiString itsMinText;
  bool fTempMaxCorrection;
  bool fTempMinCorrection;
  bool fUseBackupTime;
  bool fUseBackupTimeForward;
  bool fBackupReported;
  bool fBackupDayForThisPar;
  bool fMoonPhase;
  NFmiPoint itsPreviousPoint;
  float itsAlternatingSizeFactor;  // for symbols

 private:
  NFmiDataIdent itsDataIdent;

};  // class NFmiParamRect

// ----------------------------------------------------------------------
/*!
 * Void constructor
 */
// ----------------------------------------------------------------------

inline NFmiParamRect::NFmiParamRect()
    : fModifierUsed(false),
      itsInterval2NumberMin(kFloatMissing),
      itsValueIntervalMin(kFloatMissing),
      fAllowMissing(false),
      fUseFromStorage(false),
      fUseFromStorageInFrontOf(false),
      fUseFromStorageConditionally(false),
      fPutInStorage(false),
      itsStorageQueue(1),
      fIsProbability(false),
      itsRealPar(0),
      itsValueFactor(1.),
      fParamErrorReported(false),
      fLevelErrorReported(false),
      fTimeErrorReported(false),
      itsNumOfMissing(0),
      itsMultiMapping(nullptr),
      itsCurrentParamArray(0),
      itsMultiParams(nullptr),
      itsFirstExtremRelHour(kLongMissing),
      itsFirstExtremYear(kLongMissing),
      itsModifier(kNoneModifier),
      itsAreaModifier(kNoneModifier),
      itsValueOption(kNoneValueOption),
      itsIdentPar(kFmiTemperature),
      itsRandomInterval(0.),
      fRandomModifying(false),
      itsEquiDistance(0.),
      itsEquiDistanceHalfInterval(0.),
      itsEquiRadius(0.),
      fMarkingValue(true),
      itsSymbolGroupOrder(0),
      fMeanWindToMax(false),
      itsRoundingNumber(kLongMissing),
      fSupplementForMissing(false),
      itsMissingString(nullptr),
      itsAlternating(NFmiPoint(0., 0.)),
      fTempNotMean(false),
      itsRotatingAngle(kFloatMissing),
      itsMaxText(NFmiString("None")),
      itsMinText(NFmiString("None")),
      fTempMaxCorrection(false),
      fTempMinCorrection(false),
      fUseBackupTime(false),
      fUseBackupTimeForward(false),
      fBackupReported(false),
      fBackupDayForThisPar(false),
      fMoonPhase(false),
      itsPreviousPoint(NFmiPoint(-1., -1.)),
      itsAlternatingSizeFactor(-1.)

{
  itsStationLoopActivity.startIndex = 0;
  itsIntegrationPeriod.period = kUnsignedLongMissing;
  itsIntegrationPeriod.startWeight = kFloatMissing;
}

// ----------------------------------------------------------------------
/*!
 * Constructor
 *
 * \param theParam Undocumented
 * \param theRect Undocumented
 * \param theLogFile Undocumented
 * \param theMaxLoopNum Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiParamRect::NFmiParamRect(const NFmiDataIdent& theParam,
                                    const NFmiRect& theRect,
                                    std::ofstream* theLogFile,
                                    unsigned short theMaxLoopNum)
    : NFmiRect(theRect),
      fModifierUsed(false),
      itsInterval2NumberMin(kFloatMissing),
      itsValueIntervalMin(kFloatMissing),
      fAllowMissing(false),
      fUseFromStorage(false),
      fUseFromStorageInFrontOf(false),
      fUseFromStorageConditionally(false),
      fPutInStorage(false),
      fIsProbability(false),
      itsRealPar(0),
      itsCurrentParamValue(kFloatMissing),
      itsValueFactor(1.),
      fParamErrorReported(false),
      fLevelErrorReported(false),
      fTimeErrorReported(false),
      itsNumOfMissing(0),
      itsMultiMapping(nullptr),
      itsCurrentParamArray(0),
      itsMultiParams(nullptr),
      itsFirstExtremYear(kLongMissing),
      itsModifier(kNoneModifier),
      itsAreaModifier(kNoneModifier),
      itsValueOption(kNoneValueOption),
      itsIdentPar(kFmiTemperature),
      itsRandomInterval(0.),
      fRandomModifying(false),
      itsEquiDistance(0.),
      itsEquiDistanceHalfInterval(0.),
      itsEquiRadius(0.),
      fMarkingValue(true),
      itsSymbolGroupOrder(0),
      fMeanWindToMax(false),
      itsRoundingNumber(kLongMissing),
      fSupplementForMissing(false),
      itsMissingString(nullptr),
      itsAlternating(NFmiPoint(0., 0.)),
      fTempNotMean(false),
      itsRotatingAngle(kFloatMissing),
      itsMaxText(NFmiString("None")),
      itsMinText(NFmiString("None")),
      fTempMaxCorrection(false),
      fTempMinCorrection(false),
      fUseBackupTime(false),
      fUseBackupTimeForward(false),
      fBackupReported(false),
      fBackupDayForThisPar(false),
      fMoonPhase(false),
      itsPreviousPoint(NFmiPoint(-1., -1.)),
      itsAlternatingSizeFactor(-1.),
      itsDataIdent(theParam)
{
  itsLogFile = theLogFile;
  itsMaxLoopNum = theMaxLoopNum;
  itsIntegrationPeriod.period = kUnsignedLongMissing;
  itsIntegrationPeriod.startWeight = kFloatMissing;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline void NFmiParamRect::SetAlternatingSizeFactor(float theFactor)
{
  itsAlternatingSizeFactor = theFactor;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline float NFmiParamRect::GetAlternatingSizeFactor() const
{
  return itsAlternatingSizeFactor;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline void NFmiParamRect::SetMoonPhase()
{
  fMoonPhase = true;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline bool NFmiParamRect::IsMoonPhase() const
{
  return fMoonPhase;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline void NFmiParamRect::SetMaxCorrection()
{
  fTempMaxCorrection = true;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------
inline void NFmiParamRect::SetMinCorrection()
{
  fTempMinCorrection = true;
}
// ----------------------------------------------------------------------
/*!
 * Set processing order in SymbolGroup
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiParamRect::IsMaxMinPlotting() const
{
  return itsMaxText != NFmiString("None");
}
// ----------------------------------------------------------------------
/*!
 * Set processing order in SymbolGroup
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiParamRect::SetIdentPar(unsigned long theIdentPar)
{
  itsIdentPar = theIdentPar;
}
// ----------------------------------------------------------------------
/*!
 * Set processing order in SymbolGroup
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline unsigned long NFmiParamRect::GetIdentPar() const
{
  return itsIdentPar;
}
// ----------------------------------------------------------------------
/*!
 * Set processing order in SymbolGroup
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiParamRect::SetOrder(unsigned long theOrder)
{
  itsSymbolGroupOrder = theOrder;
}
// ----------------------------------------------------------------------
/*!
 * Get processing order in SymbolGroup
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline unsigned long NFmiParamRect::GetOrder() const
{
  return itsSymbolGroupOrder;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiDataIdent NFmiParamRect::GetDataIdent() const
{
  return itsDataIdent;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param pressParam Undocumented
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiParamRect::SetPressParam(NFmiPressParam* pressParam)
{
  itsPressParam = pressParam;
  return true;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline long NFmiParamRect::NumOfMissing() const
{
  return itsNumOfMissing;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiParamRect::InitMissing()
{
  itsNumOfMissing = 0;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiParamRect::IsNewScaling() const
{
  return fNewScaling;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param newScaling Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiParamRect::SetNewScaling(bool newScaling)
{
  fNewScaling = newScaling;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param newLanguage Undocumented, unused
 */
// ----------------------------------------------------------------------

inline void NFmiParamRect::SetLanguage(FmiLanguage newLanguage) {}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param newLanguage Undocumented, unused
 */
// ----------------------------------------------------------------------

inline bool NFmiParamRect::IsEquiDistanceMode() const
{
  return itsEquiDistanceHalfInterval > 0.;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param newLanguage Undocumented, unused
 */
// ----------------------------------------------------------------------

inline bool NFmiParamRect::IsEquiDistanceAndCorrMode() const
{
  return itsEquiRadius > 0.;
}
#endif  // NFMIPARAMRECT_H

// ======================================================================
