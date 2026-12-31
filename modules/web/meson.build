# cz-kay-webview: AKWebView, a node that shows a web page. A library of its own, so cz-kay doesn't depend on WebKit.

webview_op = get_option('webview')
webview_missing = ''

# For what uses it as a subproject: not found unless it's built
cz_kay_webview_dep = dependency('', required : false)

if webview_op != 'disabled'
    wpe_webkit_dep   = dependency('wpe-webkit-2.0', version : '>= 2.54', required : false, include_type : 'system')
    wpe_platform_dep = dependency('wpe-platform-2.0', version : '>= 2.54', required : false, include_type : 'system')

    if not wpe_webkit_dep.found() or not wpe_platform_dep.found()
        webview_missing = 'WPE WebKit 2.54 (wpe-webkit-2.0, wpe-platform-2.0) was not found'
    elif (not cpp.has_function('webkit_web_view_drag_update', dependencies : wpe_webkit_dep)
          or not cpp.has_function('webkit_web_view_set_obscured_content_insets', dependencies : wpe_webkit_dep)
          or not cpp.has_function('webkit_web_view_pinch_update', dependencies : wpe_webkit_dep))
        webview_missing = 'this WPE WebKit lacks the API added by cz-webkit (or an older one was built)'
    endif

    if webview_missing != '' and webview_op == 'enabled'
        error('cz-kay-webview: ' + webview_missing)
    endif
endif

if webview_op == 'disabled'
    message('cz-kay-webview: disabled')
elif webview_missing != ''
    message('cz-kay-webview: not built, ' + webview_missing)
else
    # WebKit may not be where the system looks for libraries (cz-webkit's isn't)
    wpe_webkit_libdir = wpe_webkit_dep.get_variable(pkgconfig : 'libdir', internal : 'libdir')
    webview_rpath = wpe_webkit_libdir.startswith('/usr/lib') and not wpe_webkit_libdir.contains('cz-webkit') ? '' : wpe_webkit_libdir

    cz_kay_webview = library(
        'cz-kay-webview',
        sources : files(
            'CZ/AK/Web/AKGLibLoop.cpp',
            'CZ/AK/Web/AKWebInput.cpp',
            'CZ/AK/Web/AKWebPlatform.cpp',
            'CZ/AK/Web/AKWebView.cpp'),
        include_directories : ['.'],
        dependencies : [
            cz_kay_dep,
            wpe_webkit_dep,
            wpe_platform_dep,
            dependency('libdrm'),
            dependency('egl')],
        soversion : VERSION_MAJOR,
        build_rpath : webview_rpath,
        install_rpath : webview_rpath,
        install : true)

    install_headers(
        'CZ/AK/Web/AKGLibLoop.h', # For the apps that use GLib before they show a page
        'CZ/AK/Web/AKWebPlatform.h',
        'CZ/AK/Web/AKWebView.h',
        install_dir : join_paths(HEADERS_INSTALL_DIR, 'CZ/AK/Web'))

    cz_kay_webview_dep = declare_dependency(
        dependencies : [cz_kay_dep, wpe_webkit_dep, wpe_platform_dep],
        include_directories : ['.'],
        link_with : cz_kay_webview)

    pkg.generate(
        cz_kay_webview,
        name : 'cz-kay-webview',
        description : 'Web pages in Kay (WPE WebKit).',
        version : meson.project_version(),
        filebase : 'cz-kay-webview',
        subdirs : ['CZ', 'CZ/AK/Web'],
        requires : ['cz-kay', 'wpe-webkit-2.0', 'wpe-platform-2.0'])
endif
