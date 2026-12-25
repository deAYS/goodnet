# Changelog

## [0.20.1](https://github.com/Tuntii/kilim/compare/v0.20.0...v0.20.1) (2026-12-23)

### Performance

* a program carries no widget it never makes ([877633f](https://github.com/Tuntii/kilim/commit/877633f00260fd8b2b5391e4c80383fd4917dba4))
* the default rules of a new widget are read when it is made ([e12f117](https://github.com/Tuntii/kilim/commit/e12f1178b923da04f1b379675355898380371528))

## [0.20.0](https://github.com/Tuntii/kilim/compare/v0.19.0...v0.20.0) (2026-12-23)

### Features

* a colour field ([a9cb448](https://github.com/Tuntii/kilim/commit/a9cb4488361bf9f76cd3394aae579e2a30c386f9))
* a Markdown view ([3c43076](https://github.com/Tuntii/kilim/commit/3c430760e06b96d97be89044124f023c36b106b7))
* a number field ([ec959dd](https://github.com/Tuntii/kilim/commit/ec959dd7a89f84073bcf534d92bf7515a0d30803))
* a split pane ([7807e47](https://github.com/Tuntii/kilim/commit/7807e4778e94822b3dd7afed0eb03ebba5c3b950))
* copy and paste text over 1 MB on Linux ([77e0238](https://github.com/Tuntii/kilim/commit/77e0238ebab0294a4b50a5dcd5a65947b6484456))
* follow the system's dark setting on Linux, and hear of a change on every platform ([59ccfc1](https://github.com/Tuntii/kilim/commit/59ccfc18ba80a560084d116f759bd7e986617d20))
* **form:** labels in one column, each on its field's text line ([ae4f830](https://github.com/Tuntii/kilim/commit/ae4f830e8ad3c11a60a6db91d39316b51804dc19))
* scroll by parts of a notch on Linux ([996d170](https://github.com/Tuntii/kilim/commit/996d17023eec4d8c4205106d584ab0ae51607afb))
* **win32:** screen readers are told of buttons, checkboxes, fields and lists ([450bad5](https://github.com/Tuntii/kilim/commit/450bad5471a04ebfecee702ad395cdaa124b314f))

### Bug Fixes

* **input:** end a press whose release went elsewhere ([e898d45](https://github.com/Tuntii/kilim/commit/e898d456c23021aea8ab734cf2d9b18cbc3708ec)), closes [#117](https://github.com/Tuntii/kilim/issues/117)
* **jpeg:** read fill bytes before a restart marker ([764746d](https://github.com/Tuntii/kilim/commit/764746ded725f6dcc0f8524120d412c5b722022f)), closes [#116](https://github.com/Tuntii/kilim/issues/116)
* **jpeg:** read RGB, CMYK and YCCK files in their own colours ([d9e4835](https://github.com/Tuntii/kilim/commit/d9e48356cb4c14f8feff0db808fbf069d088c1f2)), closes [#115](https://github.com/Tuntii/kilim/issues/115)
* **text:** forget the kept text areas when text measures change ([28dd5d6](https://github.com/Tuntii/kilim/commit/28dd5d6d185e38ade4a550de9101d38d943a827a))
* **text:** repaint all of a text whose glyphs leave its line ([9977a52](https://github.com/Tuntii/kilim/commit/9977a52f4e930a5aed9cf74de21b23454ce55375)), closes [#118](https://github.com/Tuntii/kilim/issues/118)
* **text:** the kept area of a text tells italic from upright ([5d3cf4a](https://github.com/Tuntii/kilim/commit/5d3cf4aab326918de7e06b77ec3f63d4c5c487e3))
* **win32:** an app starts on a Windows without the Visual C++ package ([e1c25f3](https://github.com/Tuntii/kilim/commit/e1c25f3789475e989f122cf56e04f75e065fb0be))
* **x11:** a press whose release went elsewhere ends on XInput moves too ([eb5d3da](https://github.com/Tuntii/kilim/commit/eb5d3da07fd756eeadf5adc848500c0605fa0843)), closes [#117](https://github.com/Tuntii/kilim/issues/117)
* **x11:** asking where a text leaves pixels no longer changes how others measure ([b6d8b0a](https://github.com/Tuntii/kilim/commit/b6d8b0a675d0b0286f402547cd89fe252b7ae695))

### Performance

* **text:** letters of Kilim Sans are recorded without asking how far they reach ([06dfec1](https://github.com/Tuntii/kilim/commit/06dfec193b27a72a2d42fb36448843df40dc9d3e)), closes [#123](https://github.com/Tuntii/kilim/issues/123)
* **win32:** the linker drops what nothing calls ([3dbbcc9](https://github.com/Tuntii/kilim/commit/3dbbcc9ace83ccce94524a31c3d29c1803cf0ff8))

## [0.19.0](https://github.com/Tuntii/kilim/compare/v0.18.1...v0.19.0) (2026-12-23)

### ⚠ BREAKING CHANGES

* the optional second backend and the build flag that selected
it are gone; the flag now has no effect and every program uses the system's own
backend. Drop the flag from build commands, and the libraries it needed from
what you install or ship. Code that imported that backend's modules or called
its library through `win.handle` has to use the native window. On Linux that
backend could also do what the X11 one cannot: run on Wayland without XWayland,
follow the system's dark setting, scroll smoothly with a trackpad, paste very
large text, run without an X server, and draw on displays that are not 24 or
32-bit TrueColor.

### Features

* one native backend on each platform ([cb65f2a](https://github.com/Tuntii/kilim/commit/cb65f2a968aa208dc2c1f43b172d5c8cf3c1f579))

### Bug Fixes

* **windows:** timers fire on time ([d3fc74f](https://github.com/Tuntii/kilim/commit/d3fc74f2eca48eabee1a3d84ad32cf294c3d4873))

## [0.18.1](https://github.com/Tuntii/kilim/compare/v0.18.0...v0.18.1) (2026-12-23)

### Bug Fixes

* with the optional second backend, sleep until a timer is due on Windows ([3dd7026](https://github.com/Tuntii/kilim/commit/3dd7026582edf27ceab235b8a16274a94dc3906c))

## [0.18.0](https://github.com/Tuntii/kilim/compare/v0.17.0...v0.18.0) (2026-12-22)

### Features

* **menu:** context menus ([6802b18](https://github.com/Tuntii/kilim/commit/6802b184daacec5620f83d80d0febb6e016f76ee))
* **widget:** disabled widgets ([de8faca](https://github.com/Tuntii/kilim/commit/de8facacb578c203d23a6179122dcab9950a95fc))
* **window:** file and folder dialogs ([b64f89d](https://github.com/Tuntii/kilim/commit/b64f89d3758d0b952f29954cbd8a3491532a0af4))

### Bug Fixes

* **d2d:** losing the GPU device twice in a row no longer closes the app ([0bbf45b](https://github.com/Tuntii/kilim/commit/0bbf45b9c6ad18e62ba60c18b388c01edeb7abcb))
* **d2d:** resizing after a graphics driver reset no longer closes the app ([d545c2a](https://github.com/Tuntii/kilim/commit/d545c2af1d33e8c2dc948cbbdbc9a03180b09b3b))
* **window:** a file saved to a USB drive gets its extension ([d630182](https://github.com/Tuntii/kilim/commit/d6301825aac4f35c461136b77fab14f6097b364a))
* **window:** a press let go over a file dialog has ended ([9d03251](https://github.com/Tuntii/kilim/commit/9d0325143608d10f04e593060dd2aff0d1649008))
* **window:** keep the shell's DLLs loaded after a file dialog ([1dc7b15](https://github.com/Tuntii/kilim/commit/1dc7b1508501edebf58d077f53bd20cd3ae50d2b))
* **window:** no popup opens under a file dialog ([b001fb5](https://github.com/Tuntii/kilim/commit/b001fb5f1c0ef2be0e348ca346ddb29b19b324d5))
* **window:** the hover ends when a file dialog opens ([84bb98e](https://github.com/Tuntii/kilim/commit/84bb98e19d768c48fbb97744955f9c2386c9d9df))

## [0.17.0](https://github.com/Tuntii/kilim/compare/v0.16.0...v0.17.0) (2026-12-22)

### Features

* **window:** on_close can keep a window open ([2f8c734](https://github.com/Tuntii/kilim/commit/2f8c7346366e51311b3a60b0d48f15b1a64e806d))

### Bug Fixes

* **dialog:** a long message wraps, and Cancel can be renamed ([6be05b3](https://github.com/Tuntii/kilim/commit/6be05b38579ca7d543f7c30e3c32c50426d98a18))
* **dialog:** a sheet can fade a message that does not scroll ([ea73ef4](https://github.com/Tuntii/kilim/commit/ea73ef42d4fea6fb4b39618c3cf4342cdb7fedfc))
* **text:** one key, one character, also for emoji and accents ([c059801](https://github.com/Tuntii/kilim/commit/c059801edd217144320e01fba252ae2218d3a476))
* **window:** close from a handler ends run ([b146b1a](https://github.com/Tuntii/kilim/commit/b146b1a9b95d2181e2996dae5274cb55f896a187))
* **window:** the hover ends when the pointer leaves the window ([b7cd8d4](https://github.com/Tuntii/kilim/commit/b7cd8d433a59992677b07b1a4d30973e5145855a))

## [0.16.0](https://github.com/Tuntii/kilim/compare/v0.15.2...v0.16.0) (2026-12-22)

### Features

* **scroll:** the scrollbar drags ([a45300e](https://github.com/Tuntii/kilim/commit/a45300e7f12ff626747cb921f276f6ed739fc636))
* **style:** a colour for each side of a border, and opacity on parts and in transitions ([ed5ef2f](https://github.com/Tuntii/kilim/commit/ed5ef2f9e209605c0cec48b093712e396389ecd7))
* **style:** opacity, and a radius for each corner and a border width for each side ([cd4f421](https://github.com/Tuntii/kilim/commit/cd4f421c2ad824bcc085a56b0dd9273f6c4227a6))

### Bug Fixes

* **image:** round the bottom of a pill as well as its top ([35f03c2](https://github.com/Tuntii/kilim/commit/35f03c25a2a7115506178ced24a8fc619ca060a5))
* **radio:** a click picks the option under it at any row height ([701df68](https://github.com/Tuntii/kilim/commit/701df6845411e17835ee08d27ada20bb76e67063))
* **scroll:** the scroll thumb stays visible over long content ([d2af635](https://github.com/Tuntii/kilim/commit/d2af63507f7e35d1c303f4bd15ef50b593b8d1cc))

## [0.15.2](https://github.com/Tuntii/kilim/compare/v0.15.1...v0.15.2) (2026-12-22)

### Bug Fixes

* **style:** let go of inline styles that are no longer used ([7e5ae33](https://github.com/Tuntii/kilim/commit/7e5ae3340523a0d2b9e654b99a4147b598785386))

### Performance

* **style:** start many colour transitions at once without a stall ([6d82348](https://github.com/Tuntii/kilim/commit/6d82348f827aceedc91b49e3e91345aa4eaa74e0))

## [0.15.1](https://github.com/Tuntii/kilim/compare/v0.15.0...v0.15.1) (2026-12-22)

### Bug Fixes

* **font:** redraw the cedilla, the foot of 2 and the spine of S ([5475995](https://github.com/Tuntii/kilim/commit/547599567657a883a2c5db4c77ef96539349e613))

## [0.15.0](https://github.com/Tuntii/kilim/compare/v0.14.0...v0.15.0) (2026-12-22)

### Features

* **font:** draw text in Kilim Sans and let an app choose its typeface ([ef734fd](https://github.com/Tuntii/kilim/commit/ef734fd19f39ad310dd235a646a0b03804ee8c74))

### Bug Fixes

* **d2d:** keep the weight of what stands in for an unreadable font ([525c474](https://github.com/Tuntii/kilim/commit/525c474a5b5c3a4e54c44854d524cd11d53bbedd))
* **font:** draw diagonals as heavy as the stems, not heavier ([bca1db9](https://github.com/Tuntii/kilim/commit/bca1db9c214e881f4b1acde825d4d3958283e1fc))
* **memory:** let go of images that left the screen ([9cf1170](https://github.com/Tuntii/kilim/commit/9cf1170a5f20820a9c347886317ac6e4aae2cf42))
* **text:** smooth glyphs the same way on every backend ([8a1fb94](https://github.com/Tuntii/kilim/commit/8a1fb94318fbb945487cffd6481a5b22b9c3de88))
* **ui:** draw a hover the frame itself moved in its own style ([9f6cebf](https://github.com/Tuntii/kilim/commit/9f6cebf473cd0c4c158065d7d28bb1599483bd16))
* **ui:** repaint the neighbours that share a pixel with a change ([4c17aa9](https://github.com/Tuntii/kilim/commit/4c17aa9b346ff0184bff510e6024d2a30b55b4fd))
* **x11:** clip to whole pixels ([4f1ecde](https://github.com/Tuntii/kilim/commit/4f1ecde82eea209f8aadfecdda7c961cace61258))
* **x11:** keep line heights as they were with hinted metrics ([501b242](https://github.com/Tuntii/kilim/commit/501b24226ea2374c1d05db97a879c5adc390f931))
* **x11:** let Cairo free the fonts it still knows ([f7649a2](https://github.com/Tuntii/kilim/commit/f7649a20053f068507f6cc9b3962ae16beba2b2b))

### Performance

* **macos:** copy a font file once, not for every size and weight ([79c671c](https://github.com/Tuntii/kilim/commit/79c671cf8dd98acb851b16030cd96137d250f0e1))
* **ui:** repaint and present each change on its own, not all between two ([edcb507](https://github.com/Tuntii/kilim/commit/edcb5071a67612037160fe7d19f2455a82e518f9))
* **x11:** shape a text once, not in every frame ([5638655](https://github.com/Tuntii/kilim/commit/56386559d8fd692ea0d4e27a28f3ba5df1980011))

## [0.14.0](https://github.com/Tuntii/kilim/compare/v0.13.0...v0.14.0) (2026-12-21)

### Features

* **canvas:** letter spacing and line height in Font ([bcb06e8](https://github.com/Tuntii/kilim/commit/bcb06e8d5570908427bb40ca43ee8bd787e35d8b))
* **css:** letter-spacing, line-height, text-align and cursor ([091f23c](https://github.com/Tuntii/kilim/commit/091f23ce30e8e470efdc6c58d6659e3db48fcd52))
* **label:** text-align ([8ddce4b](https://github.com/Tuntii/kilim/commit/8ddce4b2c2effb8e48b74cf797a1a8b14ed0069a))
* **window:** the pointer takes the hovered widget's cursor ([72bdb56](https://github.com/Tuntii/kilim/commit/72bdb56456238016aa6ed10e5379b2d03daa52a2))

### Bug Fixes

* **canvas:** a spacing-only font's line height comes from the core face ([0fe9e1a](https://github.com/Tuntii/kilim/commit/0fe9e1ae946dedc1dd62788318dff506600ba477))
* **label:** align wrapped lines by their ink, not trailing spaces ([1f7bd2f](https://github.com/Tuntii/kilim/commit/1f7bd2f5e5b12af941c2becf5796acc3fb7a8027))
* **mac:** set the cursor again on every pointer move ([8a0824e](https://github.com/Tuntii/kilim/commit/8a0824e217c366f566c3383d9aeca9a3fdeaefa0))
* **paint:** text ink covers glyphs a tight leading or negative spacing moves ([6f668fb](https://github.com/Tuntii/kilim/commit/6f668fbca71f83a74f3abb6355602b25b330432f))
* **report:** catalogue the stage-3 stylesheet errors ([9a44904](https://github.com/Tuntii/kilim/commit/9a449044ad9ea445a7f3bfc9a37e47d8ccb47d5a))
* **ui:** the pressed widget keeps its cursor while the button is held ([aa08280](https://github.com/Tuntii/kilim/commit/aa08280af44ff5ed0da9950a5192728d4e5432de))
* **window:** free the native cursors on close ([ea11397](https://github.com/Tuntii/kilim/commit/ea11397e35c46e484f3700c546e5a6e9cf501d31))
* **wrap:** count letter spacing between words ([c6578a6](https://github.com/Tuntii/kilim/commit/c6578a665877ad51892427a2e021fbe6f0d72976))

## [0.13.0](https://github.com/Tuntii/kilim/compare/v0.12.0...v0.13.0) (2026-12-21)

### Features

* **paint:** vector paths, filled and stroked, anti-aliased on every backend ([1df8b51](https://github.com/Tuntii/kilim/commit/1df8b5107f01057ed2e7f43abd1bf4b24bd2a936))

### Bug Fixes

* **image:** a growing copy is bilinear, not nearest pixel ([977807e](https://github.com/Tuntii/kilim/commit/977807e53ff7d4dc44f3ab37177ddf7eec5fd0e3))

### Performance

* image, paint and text caches drop the least lately used, not everything ([8e713c0](https://github.com/Tuntii/kilim/commit/8e713c00b5e7ae4ddd381dd671117e2d43640849))
* **win32:** smooth curves, a 1 ms timer for frame waits, a larger text cache, frame stats ([f966185](https://github.com/Tuntii/kilim/commit/f966185904e6bdb82372e902451167c1118e725d))

## [0.12.0](https://github.com/Tuntii/kilim/compare/v0.11.0...v0.12.0) (2026-12-20)

### Features

* **canvas:** gradients, rounded images and Style[#paint](https://github.com/Tuntii/kilim/issues/paint)_background ([92f23ee](https://github.com/Tuntii/kilim/commit/92f23eed9392ed50eff7e3eb2452903ddd66f12e))
* **image:** scaled, blurred, average_color and rounded copies ([3dbfae6](https://github.com/Tuntii/kilim/commit/3dbfae60c88a1f2d1c021041448f4b755de36ffd))
* **style:** linear-gradient() backgrounds ([454d86b](https://github.com/Tuntii/kilim/commit/454d86b83e5a184ada6a8f64b2efef1627085dce))
* **widgets:** gradient backgrounds everywhere a background is drawn; rounded images ([533bef1](https://github.com/Tuntii/kilim/commit/533bef1be4a5cf44a430943d3c699ced39d86586))
* **window:** see-through windows (layered on Windows) ([8c286b7](https://github.com/Tuntii/kilim/commit/8c286b751f791fdc15ad65316b40aea361a07720))

### Bug Fixes

* **paint:** bounded paint caches, gradient variables, layered device loss ([b0c6f39](https://github.com/Tuntii/kilim/commit/b0c6f39fe7bc970c1685becfc28656d1c46fc650))

## [0.11.0](https://github.com/Tuntii/kilim/compare/v0.10.0...v0.11.0) (2026-12-20)

### Features

* **css:** parts and widget() in selectors ([89013f3](https://github.com/Tuntii/kilim/commit/89013f33d4f99cabaa36d70e860e9667e8fd90a8))
* **style:** list, scrollbar, text and arrow parts ([0a9946a](https://github.com/Tuntii/kilim/commit/0a9946adcdfd17a3769e5faee9f1188754a7e0da))
* **style:** radio and tab parts ([47566b6](https://github.com/Tuntii/kilim/commit/47566b6052cb6b6b2002411dcbada9316e682bb5))
* **style:** resolve widget parts ([eb4b315](https://github.com/Tuntii/kilim/commit/eb4b315b9d76b79d38757ad925230dafb3091785))
* **style:** slider, toggle, checkbox and progress bar parts ([5bd7312](https://github.com/Tuntii/kilim/commit/5bd731264f102a7130b9448e5eaf2dd453c524b2))

### Bug Fixes

* **style:** part rules through ancestors, widget states on items, subclasses keep parts, parts ease ([40c0957](https://github.com/Tuntii/kilim/commit/40c09574617f90ead3b82c4fc4157046509f6f8d))
* **style:** widget() only where it can work, row padding 0, safe odd part sizes ([d53f538](https://github.com/Tuntii/kilim/commit/d53f53856af84e514d0174c25de7a6292a2b9f33))

### Performance

* **style:** parts cost nothing on widgets without them ([d30d096](https://github.com/Tuntii/kilim/commit/d30d09687b31d0330b8ce089204f75a29d83a5d1))

## [0.10.0](https://github.com/Tuntii/kilim/compare/v0.9.0...v0.10.0) (2026-12-20)

### Features

* **canvas:** stroke width and soft shadows ([cb21215](https://github.com/Tuntii/kilim/commit/cb2121523160235d4f084589186266992940942f))
* **css:** border-width, border, shadow and transition ([f46c7b4](https://github.com/Tuntii/kilim/commit/f46c7b48d259495c9993796b31d93d673f0f26b2))
* **report:** queue only what the receiver takes ([221b144](https://github.com/Tuntii/kilim/commit/221b144aac7dd5ebd67b9861086352ee808a636f))
* **report:** record development errors in a local queue ([45ecc24](https://github.com/Tuntii/kilim/commit/45ecc242d75202031b1887a8d055e0565b8d3413))
* **report:** report stylesheet errors, platform failures and misuse ([c52e2b3](https://github.com/Tuntii/kilim/commit/c52e2b36cec7bc92030e64d41854abb2c6fe19c3))
* **report:** send queued reports after the window closes ([ffb9abb](https://github.com/Tuntii/kilim/commit/ffb9abb47ab24225ca50bb98b8323f750d34421b))
* **report:** send to bug.kilim.tuntii.com ([421a3a5](https://github.com/Tuntii/kilim/commit/421a3a5ef6c10e9e499ec9ee560820eef71385da))
* **style:** colour transitions ([a337420](https://github.com/Tuntii/kilim/commit/a3374200062595cb260d047d495ba2a0be344e50))
* **style:** widgets draw border widths and shadows ([325b7e1](https://github.com/Tuntii/kilim/commit/325b7e18c5d4b0ceb54f1be702cb8717e0c5de7b))

### Bug Fixes

* **report:** no panic from the send, parallel tasks still compile, nothing in release builds ([381f557](https://github.com/Tuntii/kilim/commit/381f557759eb246f3ce9984862127b6642624429))
* **style:** no fade for moved or reshown widgets, end transitions while hidden, accept transition all ([b315f15](https://github.com/Tuntii/kilim/commit/b315f15d6a04b30805208ab1967b954316771a20))

## [0.9.0](https://github.com/Tuntii/kilim/compare/v0.8.1...v0.9.0) (2026-12-20)

### Features

* **css:** bare-name variables, darker/lighter, // comments ([4989beb](https://github.com/Tuntii/kilim/commit/4989bebe1c4ae504d498c897bd20281a56a1f1ca))
* **css:** indented stylesheet form ([3402917](https://github.com/Tuntii/kilim/commit/3402917e6a61b9a41600ba77337a4af3a43226c6))
* **css:** selectors, light/dark blocks, variables, inline styles ([ab7bcca](https://github.com/Tuntii/kilim/commit/ab7bcca8fe907aa3f36800d2616859193f66ce77))
* **css:** values, colours, var/mix/calc, positioned errors ([aaba2cb](https://github.com/Tuntii/kilim/commit/aaba2cb9432bb80b2d204113444ccfb9762e4423))
* rounded rects on every canvas, and rounded widgets ([2073e28](https://github.com/Tuntii/kilim/commit/2073e28b9a4589b2996ae4c188c4fc27627b2e35))
* slider and progress bar ([998f78c](https://github.com/Tuntii/kilim/commit/998f78cf67443cc59c99c31e2a4c2fe56072aa14))
* **style:** Ui resolves styles before layout; stylesheet on Ui and Window ([3dc28d4](https://github.com/Tuntii/kilim/commit/3dc28d49b9a9a18b68eb80cbeb31d4d022e28c2b))
* **style:** widget ids, classes and states; a styler with cascade, inheritance and interning ([b303296](https://github.com/Tuntii/kilim/commit/b303296f7378a40a7286cdf9eb0f49afe8572abe))
* toggle, radio group, tabs, panel, primary buttons, colour helpers ([41b73a9](https://github.com/Tuntii/kilim/commit/41b73a93f31551c2f7842edf6b30e8e5e46ca7d8))

### Bug Fixes

* **css:** bound nested selector lists, keep multi-line CSS meaning, blank-line indents ([83b3512](https://github.com/Tuntii/kilim/commit/83b351275513e89d4469080780437235eec4b343))
* **style:** local container hover, overlays follow their owner, clearer parse errors ([bb79804](https://github.com/Tuntii/kilim/commit/bb7980467173ea5efa339cc4caa83d2d08ef76ab))
* **style:** restyle hidden pages and reused modals, derived variables, keyboard :checked, parser limits ([5a8d2fc](https://github.com/Tuntii/kilim/commit/5a8d2fc27289511e145a04e450eb2e68a3834e9f))

## [0.8.1](https://github.com/Tuntii/kilim/compare/v0.8.0...v0.8.1) (2026-12-19)

### Bug Fixes

* **x11:** keep the canvas's font in step with Cairo's after pop_clip ([30dc0fe](https://github.com/Tuntii/kilim/commit/30dc0fea738e212d8895f6c702e3d71f19dd076d))

## [0.8.0](https://github.com/Tuntii/kilim/compare/v0.7.0...v0.8.0) (2026-12-19)

### Features

* font sizes and weights in Canvas on every backend ([151e09a](https://github.com/Tuntii/kilim/commit/151e09a0988e2261a7a3457b2ad2982cc1f08331))
* Image.from_jpeg, a baseline JPEG decoder in iyi ([c3612bc](https://github.com/Tuntii/kilim/commit/c3612bcd1268ba77f8d860eae818e23a19938896))
* mark the list row under the pointer ([54be248](https://github.com/Tuntii/kilim/commit/54be248d5e2da4eecd590c3e4e7abe95bf17e13f))

### Bug Fixes

* JPEG reading never panics on a cut or damaged file ([b488ca9](https://github.com/Tuntii/kilim/commit/b488ca9f4bcad507c1caf9143b469d003c7e2d06))
* **jpeg:** refuse a DC prediction past 11 bits, clamp IDCT sums as floats ([80dda79](https://github.com/Tuntii/kilim/commit/80dda79ee62734481f8a6fcc3b582aa2f8d96023))

## [0.7.0](https://github.com/Tuntii/kilim/compare/v0.6.1...v0.7.0) (2026-12-18)

### Features

* images: `Canvas#draw_image` on every backend and an ImageView ([74284b6](https://github.com/Tuntii/kilim/commit/74284b6fb4b76a6b1b5a10c4881b6c61651716cd))
* light and dark palettes, and the system's dark mode setting ([30c2d12](https://github.com/Tuntii/kilim/commit/30c2d129508e6e1f9cd3959b533d688a59b27115))

### Bug Fixes

* keep the registry binding out of win32.iyi ([efacdd7](https://github.com/Tuntii/kilim/commit/efacdd72a014f538eaf2c9abc7c8503e997507b6))

## [0.6.1](https://github.com/Tuntii/kilim/compare/v0.6.0...v0.6.1) (2026-12-18)

### Bug Fixes

* **macos:** pass and return CGRect the x86-64 way ([6552004](https://github.com/Tuntii/kilim/commit/655200457ebeecd2a6a73e8b4a3ab8bfba62dfdb))
