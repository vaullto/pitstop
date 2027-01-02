<div align="center">

<img src="docs/logo.svg" width="80" alt="">

<h1>Pitstop</h1>

<p dir="rtl"><b>أمر واحد يقول للـ AI إذا تعديله على الكود سليم أو لا.</b></p>

<p dir="rtl">
<a href="#التركيب">التركيب</a> &nbsp;·&nbsp;
<a href="#شنو-يسوي">شنو يسوي</a> &nbsp;·&nbsp;
<a href="#شوف-الـ-ai-وهو-يشتغل">الخريطة الحية</a> &nbsp;·&nbsp;
<a href="#الأرقام">الأرقام</a> &nbsp;·&nbsp;
<a href="README.md">English</a>
</p>

<p>
<img src="https://img.shields.io/badge/C%2B%2B-CMake%20%C2%B7%20Visual%20Studio-3b82f6?style=flat-square&labelColor=1b2130" alt="C++">
<img src="https://img.shields.io/badge/C%23-.NET%208%20and%20newer-8b5cf6?style=flat-square&labelColor=1b2130" alt="C#">
<img src="https://img.shields.io/badge/Python-pytest%20%C2%B7%20unittest-0d9488?style=flat-square&labelColor=1b2130" alt="Python">
<img src="https://img.shields.io/badge/JavaScript%20%C2%B7%20TypeScript-Vitest%20%C2%B7%20Jest%20%C2%B7%20Mocha%20%C2%B7%20Node-ca8a04?style=flat-square&labelColor=1b2130" alt="JavaScript, TypeScript">
<img src="https://img.shields.io/badge/Roblox-Luau%20%C2%B7%20Rojo-e11d48?style=flat-square&labelColor=1b2130" alt="Roblox">
<img src="https://img.shields.io/badge/runs%20on-Windows%20%C2%B7%20Linux-64748b?style=flat-square&labelColor=1b2130" alt="Windows, Linux">
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-d97706?style=flat-square&labelColor=1b2130" alt="MIT"></a>
</p>

<picture>
  <source media="(prefers-reduced-motion: reduce)" srcset="docs/galaxy.jpg">
  <img src="docs/galaxy.webp" width="100%" alt="الخريطة الحية لمشروع LevelDB: الـ AI يعدّل دالة، يخرب اختبار بعيد عنها أربع خطوات، تصطف الدوال اللي بينهم، وبعد الإصلاح تنجح كل الاختبارات.">
</picture>

</div>

<div dir="rtl">

<br>

الـ AI يشتغل بدورة: يعدّل، يبني، يختبر، يقرأ النتيجة. في المشاريع الكبيرة الدورة بطيئة لأن كل الاختبارات تشتغل من جديد، ومكلفة لأنه يقرأ آلاف الأسطر عشان يلقى سطرين.

«Pitstop» يختصر الاثنين. يشغّل بس الاختبارات اللي وصلها التعديل، ويقول بكم سطر شنو الغلط، وشنو الصح، وشلون التعديل وصل له.

<br>

</div>

<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/speed-ar-small-dark.svg">
  <source media="(max-width: 600px)" srcset="docs/speed-ar-small-light.svg">
  <source media="(prefers-color-scheme: dark)" srcset="docs/speed-ar-dark.svg">
  <img src="docs/speed-ar-light.svg" width="100%" alt="كم ثانية لين يدري الـ AI إن تعديله سليم. مشروع Abseil وما تغيّر شي: 0.1 مع Pitstop و80 بدونه. تعديل يوصل لـ 28 اختبار: 27 و91. مشروع Polly وما تغيّر شي: 0.1 و61. تعديل يوصل لمشروعين اختبارات من 5: 7 و63. تعديل في الأساس اللي يستخدمه الكل: 58 و87.">
</picture>

<div dir="rtl">

## التركيب

**خل الـ AI يركبه لك.** انسخ هذا في ChatGPT أو Claude Code، وهو يكمل:

</div>

```text
Install Pitstop on this computer by following https://github.com/vaullto/pitstop/blob/main/INSTALL.md
and connect it to this project.
```

<div dir="rtl">

**أو بيدك.** لازم يكون عندك Git وVisual Studio (مع «Desktop development with C++‎»):

</div>

```sh
git clone https://github.com/vaullto/pitstop
cd pitstop
.\install.cmd          # on Linux: ./install.sh
```

<div dir="rtl">

وبعدها داخل مشروعك:

</div>

```
pitstop init
```

<div dir="rtl">

من بعدها الـ AI يشغّل `pitstop` بعد كل تعديل. كل الخطوات، وشنو تسوي إذا وحدة ما ضبطت، وشلون تشيله، كلها في [INSTALL.md](INSTALL.md).

## شنو يسوي

<table>
<tr>
<td width="50%" valign="top">

### يشغّل أقل

بس الاختبارات اللي وصلها التعديل. الباقي ما تغيّر، فما له داعي يشتغل.

والبناء يبدأ بالخلفية أول ما الـ AI يعدّل، فإذا طلب الفحص يكون أغلبه خالص.

</td>
<td width="50%" valign="top">

### يقول أكثر

تحت كل خطأ يكتب شنو الصح: الاسم الصحيح ومكانه، أو الملف الناقص.

وفي Python وJavaScript وRoblox ما في compiler يطلّع الأغلاط، فـ Pitstop يطلّعها بنفسه: اسم مو موجود، أو `import` غلط، أو دالة مو موجودة في الملف الثاني.

وتحت كل اختبار خرب يكتب أي تعديل خرّبه، والدوال اللي بينهم. واللي كان خربان من قبل يقول لك عنه، فما يضيع الـ AI وقته عليه.

</td>
</tr>
<tr>
<td valign="top">

### يعرف الكود

الأمر `pitstop show` يعرض الدالة وكل شي يعتمد عليها، القريب والبعيد. وتعطيه رسالة من الشاشة ويوديك للكود اللي كتبها.

والأمر `pitstop rename` يغيّر الاسم بكل مكان ويفحص، وإذا خرّب شي يرجّع كل الملفات مثل ما كانت.

</td>
<td valign="top">

### ما يخلي الـ AI يوقف بدري

إذا قال خلصت والكود خربان، يرجّعه يصلح.

يشتغل مع Claude Code وCodex وGemini CLI وCursor.

</td>
</tr>
<tr>
<td valign="top">

### يفحص نسخة الزباين

الأمر `pitstop release` يبني النسخة النهائية، ويشغّل عليها كل الاختبارات، ويشوف الملفات نفسها: مكتبة ناقصة، نسخة Debug بالغلط، مفتاح سري منسي.

</td>
<td valign="top">

### يوريك الشغل قدامك

خريطة حية للكود تنفتح جنب المحادثة في تطبيق ChatGPT وتطبيق Claude. تطير لكل تعديل، وتوريك الطريق من التعديل للاختبار اللي خرب.

</td>
</tr>
</table>

ملف واحد، ما يحتاج إلا الأدوات اللي تبني وتختبر فيها أصلًا، وما يغيّر شي في كودك. اللي يبنيه يحطه في مجلد خاص فيه اسمه <code dir="ltr">.pitstop</code>.

## مع شنو يشتغل

- **C++‎** مع CMake أو Visual Studio.
- **C#‎** مع ‎.NET 8 وأحدث.
- **Python** مع pytest وunittest.
- **JavaScript وTypeScript** مع Vitest وJest وMocha وNode. وفي برامج Electron يربط كود الشاشة بالكود اللي يرد عليه في البرنامج.
- **Roblox** إذا السكربتات ملفات على الكمبيوتر، مثل Rojo. السكربتات اللي داخل Roblox Studio بس ما يشوفها.

## الأمر <code dir="ltr">/pitstop</code>

اكتبه قبل طلبك، والـ AI يسوي الشغل كله بـ Pitstop: يشوف شنو يتأثر، يفحص كل تعديل، وما يقول خلصت إلا إذا كل شي سليم.

</div>

```
/pitstop fix the crash when saving
```

<div dir="rtl">

وتقدر تكتب طلبك بالعربي. وإذا كتبته لحاله، يقول لك شلون وضع المشروع.

- **في تطبيق ChatGPT:** اكتب `/` واختر Pitstop.
- **في Claude Code:** اكتب <code dir="ltr">/pitstop</code>.
- **في Codex داخل الـ terminal:** اكتب <code dir="ltr">$pitstop</code>.

## شوف الـ AI وهو يشتغل

كل نجمة دالة، وكل شمس ملف، وكل ذراع قسم من المشروع، والحلقات هي الاختبارات. الأبيض هو اللي انعدّل، والأحمر هو اللي خرب. والخط المتقطع معناه «أغلب الظن، بس مو أكيد».

المذنب هو الـ AI: يطير للدالة اللي يعدّلها، وإذا خرب اختبار تصطف الدوال من التعديل لين الخراب خطوة خطوة.

التركيب يضيفها للتطبيقين. سكّر التطبيق وافتحه مرة وحدة، وبعدها:

- **في ChatGPT:** ركّب Pitstop من Plugins، واكتب `pitstop galaxy` مرة وحدة في كل مشروع، وافتح الملف اللي ينتهي بـ <code dir="ltr">.galaxy</code> من المحادثة.
- **في Claude:** قول له يفتح لك مجرة مشروعك.

تشتغل في التطبيق اللي على الكمبيوتر بس، لأن الكود يبقى على جهازك.

## الأرقام

- **السرعة:** الرسم اللي فوق على مشروعين حقيقيين كبار، بدون ما نغيّر فيهم شي.
- **القراءة:** إذا خرب اختبار في Abseil، الـ AI يقرأ 1,600 حرف بدل 25,000.
- **ما يفوّت شي:** خرّبنا Abseil متعمدين في 10 أماكن وPolly في 8، وقارنا مع تشغيل كل الاختبارات. Pitstop مسك كل اختبار لازم يفشل: 16 في Abseil و95 في Polly. وفي Python وJavaScript خرّبنا خمس مشاريع عشوائي 105 مرات، وكل مرة طلعت نفس النتيجة.
- **منو يستدعي منو:** في LevelDB يعرف 99.4% من الروابط الحقيقية، و99.4% من اللي يقوله صح. وفي React Hook Form، وهو TypeScript، يعرف 99.9%.

## لازم تعرف

- يشغّل الاختبارات، ما يكتبها. وبدون اختبارات يقول لك بس إن الكود ينبني، أو في Python وJavaScript وRoblox إنه ما يشوف غلط.
- الأغلاط في هاللغات ما يقولها إلا إذا كان متأكد، فما يمسكها كلها.
- إذا تغيّر أي ملف غير الكود، يشغّل كل الاختبارات احتياطًا. تقدر تحدد الملفات المهمة بـ `data` داخل <code dir="ltr">.pitstop.conf</code>.
- الاختبارات اللي تعتمد على النت أو الساعة اكتبها تحت `always`.
- الأمر `pitstop slow` يقول لك شنو اللي ياكل الوقت.

كل الأوامر والإعدادات والأرقام في [README.md](README.md)، واللي تغيّر في كل نسخة في [CHANGELOG.md](CHANGELOG.md).

</div>
