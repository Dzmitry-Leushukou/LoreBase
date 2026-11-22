import argparse
import json
import os
from pathlib import Path
import subprocess
import urllib.error
import urllib.parse
import urllib.request

CONFIG = dict(line.split('=', 1) for line in (Path(__file__).resolve().parents[1] / '.env').read_text().splitlines() if line and not line.startswith('#'))
BASE_URL = os.environ.get('LORE_API_URL', 'http://127.0.0.1:' + CONFIG['GATEWAY_PORT'])


def api(method, path, body=None, token=None):
    headers = {'Content-Type': 'application/json'}
    if token:
        headers['Authorization'] = 'Bearer ' + token
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(BASE_URL + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            return response.status, json.load(response)
    except urllib.error.HTTPError as error:
        data = error.read()
        status = error.code
        error.close()
        return status, json.loads(data)


def checked(method, path, body=None, token=None, expected=200):
    status, result = api(method, path, body, token)
    if status != expected:
        raise RuntimeError(method + ' ' + path + ': ' + str(status) + ' ' + str(result))
    return result


def sign_in(name, password):
    return checked('POST', '/auth/login', {'login': name, 'password': password})


def ensure_users():
    owner = sign_in(CONFIG['SUPERADMIN_LOGIN'], CONFIG['SUPERADMIN_PASSWORD'])
    users = {'superadmin': owner}
    for role, name in [('admin', 'demo_admin'), ('moderator', 'demo_moderator'), ('user', 'demo_reader')]:
        status, body = api('POST', '/auth/register', {'login': name, 'password': CONFIG['DEMO_PASSWORD']})
        if status not in (201, 409):
            raise RuntimeError('Cannot prepare demo account: ' + str(body))
        session = sign_in(name, CONFIG['DEMO_PASSWORD'])
        if session['user']['role'] != role:
            checked('PUT', '/users/' + session['user']['id'] + '/role', {'role': role}, owner['access_token'])
            session = sign_in(name, CONFIG['DEMO_PASSWORD'])
        users[role] = session
    return users


def internal_seed(payload):
    result = subprocess.run(['docker', 'compose', 'exec', '-T', 'article-service', '/app/bin/article_seed'], input=json.dumps(payload), capture_output=True, text=True, encoding='utf-8', cwd=Path(__file__).resolve().parents[1], timeout=30)
    if result.returncode:
        raise RuntimeError('Internal article seeding failed: ' + result.stderr[-1000:])
    return json.loads(result.stdout)


ARTICLES = [
    ('the-witcher', None, 'The Witcher', 'Ведьмак', 'A living atlas of the Continent. Explore [[witcher-characters]] and the stories of its people.', 'Живая энциклопедия Континента. Истории героев, чудовищ и древней магии.'),
    ('witcher-characters', 'the-witcher', 'Characters', 'Персонажи', 'Witchers, sorceresses and rulers shape the Continent. Meet [[geralt-of-rivia]].', 'Ведьмаки, чародейки и правители меняют судьбу Континента.'),
    ('geralt-of-rivia', 'witcher-characters', 'Geralt of Rivia', 'Геральт из Ривии', 'Geralt is a witcher trained at Kaer Morhen. His silver sword faces monsters, while his choices shape the lives of people.', 'Геральт — ведьмак из школы Волка. Серебряный меч помогает ему сражаться с чудовищами.'),
    ('kaer-morhen', 'geralt-of-rivia', 'Kaer Morhen', None, 'The mountain fortress is a winter refuge and training ground for witchers.', None),
    ('heroes-of-might-and-magic', None, 'Heroes of Might and Magic', 'Герои Меча и Магии', 'An atlas of enchanted kingdoms, ancient dragons and strategic adventure. Explore [[heroes-factions]].', 'Энциклопедия волшебных королевств, древних драконов и великих сражений.'),
    ('heroes-factions', 'heroes-of-might-and-magic', 'Factions', 'Фракции', 'Each faction brings a distinct army and a different approach to adventure. The [[rampart]] shelters forest guardians.', 'Каждая фракция обладает своей армией и традициями. Лесные защитники живут в Оплоте.'),
    ('rampart', 'heroes-factions', 'Rampart', 'Оплот', 'The Rampart is home to elves, unicorns and green dragons. Its forest settlements value patience and harmony.', 'Оплот — дом эльфов, единорогов и зелёных драконов. Драконы защищают древние леса.'),
    ('green-dragons', 'rampart', 'Green Dragons', None, 'Green dragons defend the forests with their powerful breath and ancient wisdom.', None)
]


def seed_articles(users):
    created = 0
    for slug, parent, title, russian_title, text, russian_text in ARTICLES:
        for language, heading, markdown in [('en', title, text), ('ru', russian_title, russian_text)]:
            if heading is None:
                continue
            status, existing = api('GET', '/nodes/' + slug + '/translations/' + language)
            if status == 200:
                continue
            if status != 404:
                raise RuntimeError('Cannot inspect demo article: ' + str(existing))
            payload = {'slug': slug, 'parent_slug': parent or '', 'language': language, 'title': heading, 'markdown': '# ' + heading + '\n\n' + markdown + '\n', 'author_id': users['user']['user']['id']}
            internal_seed(payload)
            if slug in ('geralt-of-rivia', 'rampart') and language == 'en':
                payload['markdown'] += '\n## Field notes\n\nCommunity researchers continue to improve this article.\n'
                internal_seed(payload)
            created += 1
    return created


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--users-only', action='store_true')
    options = parser.parse_args()
    users = ensure_users()
    count = 0 if options.users_only else seed_articles(users)
    print(json.dumps({'users': {role: session['user']['login'] for role, session in users.items()}, 'created_translations': count}, ensure_ascii=False))


if __name__ == '__main__':
    main()
