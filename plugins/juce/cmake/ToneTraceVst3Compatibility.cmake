# The pinned JUCE wrapper caches automation flags at construction. Refresh
# visibility with titles so hosts can rescan without invalidating band IDs.
function(tonetrace_configure_vst3)
  set(client juce_audio_plugin_client_VST3)
  file(READ "${JUCE_MODULES_DIR}/juce_audio_plugin_client/${client}.cpp" wrapper)
  # Avoid modifying the SDK sources. Fail closed on adapter drift.
  function(replace_once before after)
    string(FIND "${wrapper}" "${before}" first)
    string(FIND "${wrapper}" "${before}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
      message(FATAL_ERROR "JUCE VST3 parameter adapter changed. Review band visibility.")
    endif()
    string(REPLACE "${before}" "${after}" wrapper "${wrapper}")
    set(wrapper "${wrapper}" PARENT_SCOPE)
  endfunction()
  replace_once("            updateParameterInfo();\n\n            // Is this a meter?"
               "            // Is this a meter?")
  replace_once("            valueNormalized = info.defaultNormalizedValue;"
               "            updateParameterInfo();\n            valueNormalized = info.defaultNormalizedValue;")
  set(anchor "auto anyUpdated = updateParamIfChanged (info.title, param.getName (128));")
  set(refresh [=[
            if (const auto* identified = dynamic_cast<const AudioProcessorParameterWithID*> (&param);
                identified != nullptr && identified->paramID.startsWith ("bandGain"))
            {
                const auto flags = param.isAutomatable() ? Vst::ParameterInfo::kCanAutomate
                                   : Vst::ParameterInfo::kIsHidden | Vst::ParameterInfo::kIsReadOnly;
                anyUpdated |= updateParamIfScalarChanged (info.flags, (int32) flags);
            }]=])
  replace_once("${anchor}" "${anchor}\n${refresh}")
  # A learned curve, range change or resolution change also moves faders.
  # Refresh the controller cache without writing an automation gesture.
  replace_once("        bool updateParameterInfo()\n        {"
    [=[        bool refreshBandValue()
        {
            const auto* identified = dynamic_cast<const AudioProcessorParameterWithID*> (&param);
            if (identified == nullptr || ! identified->paramID.startsWith ("bandGain"))
                return false;
            return Vst::Parameter::setNormalized (param.getValue());
        }

        bool updateParameterInfo()
        {]=])
  replace_once("                    if (param->updateParameterInfo())\n                        flags |= Vst::kParamTitlesChanged;"
    [=[                {
                    if (param->updateParameterInfo())
                        flags |= Vst::kParamTitlesChanged;
                    if (param->refreshBandValue())
                        flags |= Vst::kParamValuesChanged;
                }]=])
  replace_once("namespace juce\n{"
    "juce::String toneTraceGroupName(const juce::AudioProcessorParameterGroup&);\n\nnamespace juce\n{")
  replace_once("toString128 (info.name, group->getName());"
               "toString128 (info.name, toneTraceGroupName (*group));")
  if(APPLE)
    set(extension mm)
  else()
    set(extension cpp)
  endif()
  set(output "${CMAKE_CURRENT_BINARY_DIR}/ToneTraceVst3Wrapper.${extension}")
  file(CONFIGURE OUTPUT "${output}" CONTENT "${wrapper}" @ONLY)
  set_property(TARGET ${client} PROPERTY INTERFACE_SOURCES "${output}")
endfunction()
tonetrace_configure_vst3()
