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
  # Keep the processor's permanent ID table intact. Translate only the
  # public controller enumeration, including Options after the active bands.
  set(state "    tresult PLUGIN_API setComponentState (IBStream*) override")
  set(enumeration [=[
    int32 PLUGIN_API getParameterCount() override
    {
        const auto total = EditController::getParameterCount();
        if (auto* instance = getPluginInstance(); instance != nullptr && total > 0)
            return total - toneTraceHostBands (*instance).omitted();
        return total;
    }

    tresult PLUGIN_API getParameterInfo (int32 index, Vst::ParameterInfo& result) override
    {
        if (index < 0 || index >= getParameterCount())
            return kResultFalse;
        if (auto* instance = getPluginInstance())
            index = toneTraceHostBands (*instance).internalIndex (index);
        if (auto* entry = dynamic_cast<Param*> (parameters.getParameterByIndex (index)))
            entry->updateParameterInfo();
        return EditController::getParameterInfo (index, result);
    }

]=])
  replace_once("${state}" "${enumeration}${state}")
  replace_once("auto restartFlags = toUnderlyingType (Vst::kParamValuesChanged);"
               "auto restartFlags = toUnderlyingType (Vst::kParamValuesChanged) | Vst::kParamTitlesChanged;")
  # A slot can become active after its Param was created. The public list
  # omits unused slots completely. Keep all slots internally automatable.
  replace_once("info.flags = param.isAutomatable() ? Vst::ParameterInfo::kCanAutomate : 0;"
               "info.flags = (band != nullptr || param.isAutomatable()) ? Vst::ParameterInfo::kCanAutomate : 0;")
  replace_once("        AudioProcessorParameter& param;\n\n        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Param)"
    [=[        AudioProcessorParameter& param;
        RangedAudioParameter* const band = [this]() -> RangedAudioParameter*
        {
            auto* ranged = dynamic_cast<RangedAudioParameter*> (&param);
            return ranged && ranged->paramID.startsWith ("bandGain") ? ranged : nullptr;
        }();

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Param)]=])
  replace_once("        bool updateParameterInfo()\n        {"
    [=[        bool refreshBandValue()
        {
            return band != nullptr && Vst::Parameter::setNormalized (band->getValue());
        }

        bool updateParameterInfo()
        {]=])
  replace_once("            v = jlimit (0.0, 1.0, v);"
    [=[            v = jlimit (0.0, 1.0, v);
            if (band != nullptr)
            {
                if (! band->isAutomatable() || ! std::isfinite (v)) return false;
                v = band->convertTo0to1 (band->convertFrom0to1 ((float) v));
            }]=])
  replace_once("Vst::ParamValue toPlain (Vst::ParamValue v) const override       { return v; }"
               "Vst::ParamValue toPlain (Vst::ParamValue v) const override { return band ? band->convertFrom0to1 ((float) v) : v; }")
  replace_once("Vst::ParamValue toNormalized (Vst::ParamValue v) const override  { return v; }"
               "Vst::ParamValue toNormalized (Vst::ParamValue v) const override { return band ? band->convertTo0to1 ((float) v) : v; }")
  replace_once("                    if (param->updateParameterInfo())\n                        flags |= Vst::kParamTitlesChanged;"
    [=[                {
                    if (param->updateParameterInfo())
                        flags |= Vst::kParamTitlesChanged;
                    if (param->refreshBandValue())
                        flags |= Vst::kParamValuesChanged;
                }]=])
  replace_once("namespace juce\n{"
    "#include \"ToneTraceHostBands.h\"\n\nnamespace juce\n{")
  replace_once("return parameterGroups.size() + 1;"
               "return parameterGroups.size() + 1 - toneTraceHostBands (*get()).omittedPages();")
  replace_once("        if (auto* group = parameterGroups[unitIndex - 1])"
    [=[        const auto count = getUnitCount();
        if (unitIndex < 0 || unitIndex >= count) return kResultFalse;
        // Options is the last group in both the public and internal lists.
        if (auto* group = parameterGroups[unitIndex == count - 1 ? parameterGroups.size() - 1 : unitIndex - 1])]=])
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
