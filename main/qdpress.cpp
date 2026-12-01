// ======================================================================
/*!
 * \file
 * \brief The main program for creating press products
 */
// ======================================================================
/*!
 * \page press Press
 *
 * Undocumented program.
 *
 */
// ======================================================================

#ifdef WIN32
#pragma warning(disable : 4786)  // poistaa n kpl VC++ k‰‰nt‰j‰n varoitusta
#endif

// press
#include "DaliConditions.h"
#include "NFmiDaliWriter.h"
#include "NFmiPressErrors.h"
#include "NFmiPressManager.h"
// newbase
#include "NFmiCmdLine.h"
#include "NFmiPreProcessor.h"
#include "NFmiSettings.h"
#include "NFmiValueString.h"

#include <boost/algorithm/string/join.hpp>

#include <cstdlib>
#include <filesystem>
#include <list>
#include <stdexcept>
#include <string>
//#include <filesystem>

using namespace std;

// Keep track of errors which do not stop production but should
// make qdpress exit with failure code at the end.

list<string> errors;

namespace
{
// qdpress -J: parse the definition and write the Dali product instead of PostScript
int convert(NFmiPressProduct& theProduct,
            const NFmiFileString& theDescriptionFile,
            const std::string& theOutDir,
            const std::string& theCustomersRoot)
{
  const std::string definition = static_cast<std::string>(NFmiString(theDescriptionFile));
  std::string name = std::filesystem::path(definition).stem().string();

  // The #if blocks become conditions: the probe parse reads the definition with both branches
  // of every block to find the top level objects; the blocks are then made whole objects
  // (DaliConditions.h) and the product parses the final definition.
  DaliConditionMarker conditions;
  theProduct.RecordBlocks(true);
  theProduct.SetDaliConditions(&conditions);
  try
  {
    {
      NFmiPressProduct probe;
      probe.RecordBlocks(true);
      probe.SetDaliConditions(&conditions);
      if (!probe.ReadDescriptionFile(NFmiString(theDescriptionFile)))
        throw runtime_error("Reading the definition failed" +
                            (errors.empty() ? string() : ": " + errors.back()));
      // the top level keywords of the probe (recorded right after the keyword)
      const std::string& text = conditions.Marked();
      std::vector<std::size_t> starts;
      for (const auto& event : probe.GetBlockEvents())
      {
        if (event.offset < 0 || event.token.empty())
          continue;
        auto end = std::min(static_cast<std::size_t>(event.offset), text.size());
        if (end >= event.token.size() &&
            text.compare(end - event.token.size(), event.token.size(), event.token) == 0)
          starts.push_back(end - event.token.size());
        else
        {
          auto pos = text.rfind(event.token, end);
          if (pos != std::string::npos)
            starts.push_back(pos);
        }
      }
      conditions.Hoist(starts);
      probe.Close();
    }
    if (!theProduct.ReadDescriptionFile(NFmiString(theDescriptionFile)))
      throw runtime_error("Reading the definition failed" +
                          (errors.empty() ? string() : ": " + errors.back()));
  }
  catch (const exception& e)
  {
    // The parser reads all querydata: a missing data directory (NFmiPressProduct::ReadData)
    // stops the conversion
    const string what = e.what();
    const bool dataError =
        (what.rfind("Error: Directory ", 0) == 0 && what.find(" is empty.") != string::npos);
    throw runtime_error("Cannot convert " + definition +
                        (dataError ? " (the converter needs the product's querydata)" : "") + ": " +
                        what);
  }

  NFmiDaliWriter writer(theProduct, name, definition, NFmiDaliWriter::DefaultDataDir());
  writer.SetPrivateDataDir(NFmiDaliWriter::DefaultPrivateDataDir());
  writer.Write(theOutDir, theCustomersRoot);
  theProduct.Close();
  if (theCustomersRoot.empty())
    cout << "Converted " << definition << " to " << theOutDir << "/" << name << ".json" << endl;
  else
    cout << "Converted " << definition << " to " << theCustomersRoot << "/" << writer.Customer()
         << "/products/converted/" << name << ".json" << endl;
  return EXIT_SUCCESS;
}

void usage()
{
  cout << "Usage: qdpress [options] prefile" << endl
       << endl
       << "Available options:" << endl
       << endl
#ifdef UNIX
       << "  -c conffile" << endl
       << "  -p productname" << endl
       << "  -h pressdir\t(default from press::path)" << endl
       << "  -o outdir\t(default from press::outpath)" << endl
       << "  -n\tdisable appending product name to outdir" << endl
       << "  -l logdir\t(default from press::logpath)" << endl
       << "  -L logfile" << endl
       << "  -s dayshift" << endl
       << "  -J outdir\tconvert to a Dali product instead of writing PostScript" << endl
       << "  -C customersroot\twith -J: write the product and its superblocks to" << endl
       << "\t\t<customersroot>/<customer>/ (default from press::convertercustomerspath)" << endl
#else
       << "  -h pressdir\t(default from press::path)" << endl
       << "  -o outdir\t(default from press::outpath)" << endl
       << "  -l logdir\t(default from press::logpath)" << endl
#endif
       << endl;
}

int domain(int argc, const char** argv)
{
#ifdef UNIX
  NFmiCmdLine cmdLine(argc, argv, "nc!p!h!o!l!L!s!J!C!");
#else
  NFmiCmdLine cmdLine(argc, argv, "h!o!l!");
#endif

  if (cmdLine.Status().IsError())
  {
    usage();
    throw runtime_error(cmdLine.Status().ErrorLog().CharPtr());
  }

  if (cmdLine.NumberofParameters() != 1)
  {
    usage();
    throw runtime_error("Filename argument missing");
  }

#ifdef UNIX
  if (cmdLine.isOption('c'))
  {
    string confFile = cmdLine.OptionValue('c');
    NFmiSettingsImpl::Instance().Init(confFile);
  }
  else
  {
    NFmiSettingsImpl::Instance().Init("press/press.conf");
  }
#endif

  NFmiString dataExt[4] = {"pre", "PRE", "prt", "PRT"};

#ifdef UNIX
  if (cmdLine.isOption('p'))
  {
    string product = cmdLine.OptionValue('p');
    NFmiSettings::Set("press::product", product);
  }
  else
  {
    string p = static_cast<string>(cmdLine.Parameter(1));
    // std::filesystem::path productPath(static_cast<string>(cmdLine.Parameter(1)));
  }
#endif

  string homedir("lehtiTuoteDir=");
  if (cmdLine.isOption('h'))
  {
    string dir = cmdLine.OptionValue('h');
#ifdef UNIX
    NFmiSettings::Set("press::path", dir);
#else
    homedir += dir;
    putenv(homedir.c_str());
#endif
  }

  string logdir("lehtiLokiDir=");
  if (cmdLine.isOption('l'))
  {
    string dir = cmdLine.OptionValue('l');
#ifdef UNIX
    NFmiSettings::Set("press::logpath", dir);
#else
    logdir += dir;
    putenv(logdir.c_str());
#endif
  }

#ifdef UNIX
  if (cmdLine.isOption('L'))
  {
    string file = cmdLine.OptionValue('L');
    NFmiSettings::Set("press::logfile", file);
  }
#endif

#ifdef UNIX
  if (cmdLine.isOption('s'))
  {
    string dayshift = cmdLine.OptionValue('s');
    NFmiSettings::Set("press::dayshift", dayshift);
  }
#endif

  string outdir("lehtiOutDir=");
  if (cmdLine.isOption('o'))
  {
    string dir = cmdLine.OptionValue('o');
#ifdef UNIX
    NFmiSettings::Set("press::outpath", dir);
#else
    outdir += dir;
    putenv(outdir.c_str());
#endif
  }

#ifdef UNIX
  if (cmdLine.isOption('n'))
    NFmiSettings::Set("press::appendproduct", "false");
  else
    NFmiSettings::Set("press::appendproduct", "true");
#endif

  NFmiFileString descriptionFile(cmdLine.Parameter(1));

  bool ok = false;
  bool managerReadFailed = false;

  if (descriptionFile.Extension() == dataExt[0] || descriptionFile.Extension() == dataExt[1] ||
      descriptionFile.Extension() == dataExt[2] || descriptionFile.Extension() == dataExt[3])
  {
    NFmiPressProduct pressProduct;

#ifdef UNIX
    if (cmdLine.isOption('J'))
      return convert(pressProduct,
                     descriptionFile,
                     cmdLine.OptionValue('J'),
                     cmdLine.isOption('C')
                         ? std::string(cmdLine.OptionValue('C'))
                         : NFmiSettings::Optional<std::string>("press::convertercustomerspath", ""));
#endif

    if (pressProduct.ReadDescriptionFile(NFmiString(descriptionFile)))
    {
      NFmiPressManager manager;
      if (manager.ReadDescriptionAndWrite(pressProduct, managerReadFailed))
        ok = true;
      else
      {
        if (managerReadFailed)
          ok = false;
        else
          ok = pressProduct.WritePS();  // manager not used
      }
    }
    else
    {
      ok = false;
    }
    pressProduct.Close();

    if (errors.empty())
      return (ok ? EXIT_SUCCESS : EXIT_FAILURE);
    throw runtime_error("Encountered errors building product:\n" +
                        boost::algorithm::join(errors, "\n"));
  }

  throw runtime_error("Tuntematon tiedostotyyppi");
}
}  // namespace

int main(int argc, const char** argv)
{
  try
  {
    return domain(argc, argv);
  }
  catch (exception& e)
  {
    cerr << "Error: Caught an exception: " << e.what() << endl;
    return 1;
  }
  catch (...)
  {
    cerr << "Error: Caught an unknown exception" << endl;
    return 1;
  }
}

// ======================================================================
