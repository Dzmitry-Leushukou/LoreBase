import argparse
import json
import os
from pathlib import Path
import urllib.error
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
            raw = response.read()
            return response.status, json.loads(raw) if raw else None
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
    status, banned = api('POST', '/auth/register', {'login': 'demo_banned', 'password': CONFIG['DEMO_PASSWORD']})
    if status not in (201, 409):
        raise RuntimeError('Cannot prepare banned demo account')
    status, session = api('POST', '/auth/login', {'login': 'demo_banned', 'password': CONFIG['DEMO_PASSWORD']})
    if status == 200:
        checked('POST', '/users/' + session['user']['id'] + '/ban', {}, owner['access_token'])
    elif status != 403 or session.get('error') != 'user_banned':
        raise RuntimeError('Cannot sign in banned demo account')
    return users


def submit_and_approve(payload, author_token, moderator_token):
    proposal = checked('POST', '/proposals', payload, author_token, expected=201)
    leased = checked('POST', '/moderation/proposals/next', {}, moderator_token)
    if leased['id'] != proposal['id']:
        raise RuntimeError('Another proposal is ahead of the demo seed in the moderation queue: ' + leased['id'])
    resolved = checked('POST', '/moderation/proposals/' + proposal['id'] + '/approve', {}, moderator_token)
    if resolved['status'] != 'approved':
        raise RuntimeError('Demo proposal was not approved: ' + str(resolved))
    return resolved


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
            node_status, node = api('GET', '/nodes/' + slug)
            payload = {'language': language, 'title': heading, 'markdown': '# ' + heading + '\n\n' + markdown + '\n'}
            if node_status == 200:
                payload.update({'type': 'new_translation', 'node_id': node['id']})
            else:
                payload.update({'type': 'new_article' if parent else 'new_root', 'slug': slug})
                if parent:
                    payload['parent_id'] = checked('GET', '/nodes/' + parent)['id']
            submit_and_approve(payload, users['user']['access_token'], users['moderator']['access_token'])
            if slug in ('geralt-of-rivia', 'rampart') and language == 'en':
                current = checked('GET', '/nodes/' + slug + '/translations/en')
                update = {'type': 'text_change', 'translation_id': current['translation_id'], 'base_version_id': current['id'], 'markdown': current['markdown'] + '\n## Field notes\n\nCommunity researchers continue to improve this article.\n'}
                submit_and_approve(update, users['user']['access_token'], users['moderator']['access_token'])
            created += 1
    return created


def seed_pending(users):
    marker = 'A field report awaiting community review.'
    own = checked('GET', '/users/me/edits?limit=100', token=users['user']['access_token'])['items']
    for item in own:
        if item['status'] == 'pending' and marker in (item.get('new_text') or ''):
            return item['id']
    current = checked('GET', '/nodes/geralt-of-rivia/translations/en')
    addition = marker if marker not in current['markdown'] else 'A newly submitted note awaits source verification.'
    proposal = checked('POST', '/proposals', {'type': 'text_change', 'translation_id': current['translation_id'], 'base_version_id': current['id'], 'markdown': current['markdown'] + '\n' + addition + '\n'}, users['user']['access_token'], expected=201)
    return proposal['id']


def seed_discussion(users, pending_reports):
    token = users['user']['access_token']
    reviewer = users['moderator']['access_token']
    article = checked('GET', '/nodes/geralt-of-rivia/translations/en')
    path = '/translations/' + article['translation_id'] + '/comments'
    top = checked('GET', path + '?limit=100')['items']
    parent = next((item for item in top if item.get('text') == 'Which Geralt story would you recommend to a new reader?'), None)
    if not parent:
        parent = checked('POST', path, {'text': 'Which Geralt story would you recommend to a new reader?'}, token, 201)
    for text, account in [('The Last Wish is a wonderful place to start.', 'moderator'), ('Agreed. It introduces the world one story at a time.', 'user')]:
        replies = checked('GET', '/comments/' + parent['id'] + '/replies?limit=100')['items']
        child = next((item for item in replies if item.get('text') == text), None)
        if not child:
            child = checked('POST', path, {'text': text, 'parent_id': parent['id']}, users[account]['access_token'], 201)
        parent = child
    first = next(item for item in checked('GET', path + '?limit=100')['items'] if item.get('text') == 'Which Geralt story would you recommend to a new reader?')
    direct = checked('GET', '/comments/' + first['id'] + '/replies?limit=100')['items']
    for text in ['The Sword of Destiny is a great second collection.', 'The games are a good companion to the books.', 'Read the short stories before starting the saga.', 'The audiobooks are another welcoming introduction.']:
        if not any(item.get('text') == text for item in direct):
            checked('POST', path, {'text': text, 'parent_id': first['id']}, token, 201)
    for index in range(6):
        text = 'Field note ' + str(index + 1) + ': the books add more context to the games.'
        if not any(item.get('text') == text for item in top):
            checked('POST', path, {'text': text}, token, 201)
    reports = checked('GET', '/reports/me?limit=100', token=token)['items']
    reason = 'Please review this source citation.' if pending_reports else 'Please verify the chronology against the short stories.'
    report = next((item for item in reports if item['reason'] == reason), None)
    if not report:
        report = checked('POST', '/reports', {'type': 'article', 'target_id': article['node_id'], 'reason': reason}, token, 201)
        if not pending_reports:
            leased = checked('POST', '/moderation/reports/next', {}, reviewer)
            if leased['id'] != report['id']:
                raise RuntimeError('Unexpected report ahead of demo seed')
            checked('POST', '/moderation/reports/' + report['id'] + '/resolve', {'accepted': False, 'reason': 'The chronology has been verified.'}, reviewer)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--users-only', action='store_true')
    parser.add_argument('--published-only', action='store_true')
    options = parser.parse_args()
    users = ensure_users()
    count = 0 if options.users_only else seed_articles(users)
    if not options.users_only:
        seed_discussion(users, not options.published_only)
    pending = None if options.users_only or options.published_only else seed_pending(users)
    print(json.dumps({'pending_proposal': pending, 'users': {role: session['user']['login'] for role, session in users.items()}, 'created_translations': count}, ensure_ascii=False))


if __name__ == '__main__':
    main()
