// ======================================================================
/*!
 * \file
 * \brief Interface of class NFmiPressScaling
 */
// ======================================================================
/*!
 * \class NFmiPressScaling
 *
 * PS-tuotteiden skaalaukset hallitaan tästä luokasta.
 * Koska tämä on peritty luokista NFmiDescription ja NFmiPsWriting
 * on tämä perusluokka kaikille ps-olioille ja hallitsee
 *
 *  - ps-koodin kirjoittamisen
 *  - määrittelytiedoston lukemisen
 *  - skaalaukset
 *
 * Käytössä on kuitenkin rinnakkainen vanhempi luokkahierarkia, jossa
 * ovat esim datariippuvien sääsymbolien ja numeroiden teko.
 *
 */
// ======================================================================

#ifndef NFMIPRESSSCALING_H
#define NFMIPRESSSCALING_H

// press
#include "NFmiPressTime.h"
#include "NFmiPressTimeDescription.h"
#include "NFmiPsWriting.h"
#include "NFmiRectScale.h"
// newbase
#include "NFmiFileString.h"

class NFmiQueryData;

//! Undocumented
enum NFmiPressScalingObjects
{
  dSymbolSize,
  dRelSymbolSize,
  dPsPlaceMove,
  dSymbolPlace,
  dPrintOnce,
  dRotate,
  dRotateFirst,
  dMakeAsLast,
  dFileTimestamp,
  dNoLineFeed
};

//! Undocumented
class NFmiPressScaling : public NFmiPressTimeDescription, public NFmiPsWriting
{
  friend class NFmiDaliWriter;  // qdpress -J converter reads the parsed object

 public:
  ~NFmiPressScaling() override;
  NFmiPressScaling();
  NFmiPressScaling(const NFmiPressScaling& thePsSymbol);
  NFmiPressScaling& operator=(const NFmiPressScaling&) = default;

  int ConvertDefText(NFmiString& object) override;
  bool ReadDescription(NFmiString& retString) override = 0;
  bool ReadRemaining() override;
  virtual bool WritePS(const NFmiPoint& thePoint, FmiPressOutputMode theOutput);
  virtual bool WritePS(FmiPressOutputMode theOutput) = 0;
  virtual bool WritePSUpdatingSubText(FmiPressOutputMode theOutput);
  bool SetSize(const NFmiPoint& theSize);
  bool SetHeight(double theHeight);
  double GetHeight() const;
  bool Set(const NFmiRectScale& theRectScale, std::ofstream& theDestinationFile);
  bool SetScale(const NFmiRectScale& theRectScale);
  void Place(const NFmiPoint& thePlace);
  virtual void Move(const NFmiPoint& addPlace);
  NFmiPoint Place();
  void SetPrintOnceOn();
  void ScaleNotPlace();
  bool GetPrintOnce() const;
  virtual bool IsInParagraph();
  virtual double GetLineStep() const;
  virtual void SetLastLineStep(double step);
  virtual void SetLanguage(FmiLanguage newLanguage);
  virtual void ChangeByHours(long hours);
  virtual bool HasSubText() const;
  bool AddTimeStamp(NFmiString& theGivenFile,
                    const NFmiString& theTimeFormat = NFmiString("DDMM")) const;
  NFmiPoint GetMovePlace() const;

 protected:
  virtual void ScalePlotting();
  NFmiFileString CreatePath(const NFmiString& defaultDir,
                            const NFmiString& givenPath,
                            const NFmiString& givenDir,
                            const NFmiString& givenFile,
                            const NFmiString& extension = NFmiString());

  int GetTimestampDayGap() const { return itsTimestampDayGap; }
  bool AddValidTimeTimeStamp(NFmiString& theFile,
                             const NFmiString& theFormat,
                             const NFmiPressTime& theValidTime) const;

 private:
 protected:
  NFmiRectScale itsRectScale;  // koko kartta, tulee vasta writePs;ssä
  NFmiRect itsRelArea;
  NFmiPoint itsRectSize;
  NFmiPoint itsPlace;
  NFmiPoint itsMovePlace;  // siirtymä
  bool fPrintOnce = false;  // pakotettu kerran-vain-tulostus
  bool fScaleNotPlace = false;  // DataAlkio-jäsenet tarvii jotta ei kahteen kertaan siirrettäisi
  int itsTimestampDayGap;

};  // class NFmiPressScaling

// ----------------------------------------------------------------------
/*!
 * Void constructor
 */
// ----------------------------------------------------------------------

inline NFmiPressScaling::NFmiPressScaling()
    : itsRelArea(NFmiPoint(0., 0.), NFmiPoint(1., 1.)),
      itsRectSize(40., 40.),
      itsPlace(NFmiPoint(0., 0.)),
      itsMovePlace(NFmiPoint(0., 0.)),
      itsTimestampDayGap(kShortMissing)
{
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theOutput Undocumented
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiPoint NFmiPressScaling::GetMovePlace() const
{
  return itsMovePlace;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theOutput Undocumented
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressScaling::HasSubText() const
{
  return false;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theOutput Undocumented
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressScaling::WritePSUpdatingSubText(FmiPressOutputMode /*theOutput*/)
{
  return true;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param maxNumber Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::ChangeByHours(long hours) {}
// ---------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theHeight Undocumented
 * \return Undocumented
 */
// ---------------------------------------------------------------------

inline double NFmiPressScaling::GetHeight() const
{
  return itsRectSize.Y();
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theHeight Undocumented
 * \return Undocumented
 */
// ----------------------------------------------------------------------
inline bool NFmiPressScaling::SetHeight(double theHeight)
{
  itsRectSize.Y(theHeight);
  return isTrue;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theSize Undocumented
 * \return Undocumented
 */
// ---------------------------------------------------------------------

inline bool NFmiPressScaling::SetSize(const NFmiPoint& theSize)
{
  itsRectSize = theSize;
  return isTrue;
}

// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param thePlace Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::Place(const NFmiPoint& thePlace)
{
  itsPlace = thePlace;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param addPlace Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::Move(const NFmiPoint& addPlace)
{
  itsPlace += addPlace;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline NFmiPoint NFmiPressScaling::Place()
{
  return itsPlace;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::SetPrintOnceOn()
{
  fPrintOnce = true;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::ScaleNotPlace()
{
  fScaleNotPlace = true;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressScaling::GetPrintOnce() const
{
  return fPrintOnce;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline bool NFmiPressScaling::IsInParagraph()
{
  return false;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \return Undocumented
 */
// ----------------------------------------------------------------------

inline double NFmiPressScaling::GetLineStep() const
{
  return 0.;
}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param lineStep Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::SetLastLineStep(double lineStep) {}
// ----------------------------------------------------------------------
/*!
 * Undocumented
 *
 * \param theLanguage Undocumented
 */
// ----------------------------------------------------------------------

inline void NFmiPressScaling::SetLanguage(FmiLanguage theLanguage) {}
#endif  // NFMIPRESSSCALING_H

// ======================================================================
