# Saucer v8.0.5 waits for a non-null result even when WebView2 reports failure.
function(ydi_patch_saucer_webview2 source_file)
    file(READ "${source_file}" original)
    set(source "${original}")
    foreach(kind IN ITEMS environment controller)
        if(kind STREQUAL "environment")
            set(result_type ICoreWebView2Environment)
            set(handler completed)
        else()
            set(result_type ICoreWebView2Controller)
            set(handler created)
        endif()
        set(marker "auto ${handler} = [completion]")
        string(FIND "${source}" "${marker}" already_patched)
        if(NOT already_patched EQUAL -1)
            continue()
        endif()
        set(before "ComPtr<${result_type}> rtn{};

        auto ${handler} = [&rtn](auto, auto *${kind})
        {
            rtn = ${kind};")
        set(after "struct completion_state
        {
            ComPtr<${result_type}> result;
            HRESULT status = E_UNEXPECTED;
            bool done = false;
        };
        auto completion = std::make_shared<completion_state>();
        const auto started = GetTickCount64();

        ${marker}(HRESULT status, auto *${kind})
        {
            completion->result = ${kind};
            completion->status = status;
            completion->done = true;")
        string(FIND "${source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Cannot patch Saucer WebView2 ${kind} callback in ${source_file}")
        endif()
        string(REPLACE "${before}" "${after}" source "${source}")
    endforeach()
    if(NOT source STREQUAL original)
        set(before "        while (!rtn)
        {
            parent->native<false>()->platform->iteration();
        }

        return rtn;")
        string(FIND "${source}" "${before}" first)
        string(FIND "${source}" "${before}" last REVERSE)
        if(first EQUAL -1 OR first EQUAL last)
            message(FATAL_ERROR "Cannot patch both Saucer WebView2 wait loops in ${source_file}")
        endif()
        set(after "        while (!completion->done)
        {
            if (GetTickCount64() - started >= 10000)
            {
                return err(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
            }
            MsgWaitForMultipleObjectsEx(0, nullptr, 25, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            parent->native<false>()->platform->iteration();
        }

        if (FAILED(completion->status) || !completion->result)
        {
            return err(FAILED(completion->status) ? completion->status : E_UNEXPECTED);
        }

        return completion->result;")
        string(REPLACE "${before}" "${after}" source "${source}")
        file(WRITE "${source_file}" "${source}")
    endif()
endfunction()
