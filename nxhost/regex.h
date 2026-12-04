/*
 * nxhost/regex - власний рушій регулярних виразів для nx-next (чистий C11).
 *
 * Сумісний з .NET System.Text.RegularExpressions у тому, що вживають
 * скрипти мови: той самий синтаксис, ті самі тексти помилок шаблону
 * ("Invalid pattern '...' at offset N. ..."), робота над UTF-16 одиницями
 * (рядки nyxvm - UTF-16, як string у C#), Юнікодні \w \d \s \p{..} і
 * регістронезалежність за таблицями, знятими з самого .NET (інваріантна
 * культура - як у nx).
 *
 * Рушій бектрекінговий; від катастрофічного бектрекінгу - ліміт кроків
 * на один пошук (тоді помилка, а не зависання).
 *
 * Для скриптів - nxh_register_regex: regexTest, regexMatch, regexFindAll,
 * regexReplace з тією самою семантикою, що в C#-реалізації
 * (src/NyxilumLang/Runtime/Modules/RegexModule.cs).
 */
#ifndef NXHOST_REGEX_H
#define NXHOST_REGEX_H

#include <stdint.h>
#include "../nyxvm/include/nyxvm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NxRegex NxRegex;

/* Скомпілювати шаблон (UTF-16, без опцій - як статичні методи Regex;
 * inline-опції (?imnsx) працюють). NULL - помилка: *err - текст (UTF-8,
 * звільняти free), як Message винятку .NET. */
NxRegex *nxre_compile(const uint16_t *pat, int32_t len, char **err);
void nxre_free(NxRegex *re);

/* Кількість груп разом з 0-ю (щільна нумерація за зростанням номерів). */
int32_t nxre_groups(const NxRegex *re);

/* Один пошук у s[0..len), починаючи з позиції from; gstart - позиція для
 * \G. caps - 2 * nxre_groups елементів: початок і кінець кожної групи
 * (-1 - група не брала участі). 1 - знайдено, 0 - ні, -1 - перевищено
 * ліміт кроків (катастрофічний бектрекінг). */
int nxre_exec(const NxRegex *re, const uint16_t *s, int32_t len, int32_t from, int32_t gstart, int32_t *caps);

/* Regex.Replace(s, шаблон, заміна): усі збіги замінено за шаблоном заміни
 * ($1, ${ім'я}, $0, $&, $`, $', $+, $_, $$). *out - новий буфер (free).
 * 0 - гаразд; -1 - ліміт кроків; -2 - помилка шаблону заміни (*err). */
int nxre_replace(const NxRegex *re, const uint16_t *s, int32_t len, const uint16_t *rep, int32_t replen,
                 uint16_t **out, int32_t *out_len, char **err);

/* regexTest, regexMatch, regexFindAll, regexReplace - реєструвати ДО
 * nyx_load_*. */
void nxh_register_regex(NyxVM *vm);

#ifdef __cplusplus
}
#endif

#endif
