import os
import re
import subprocess, logging

logging.basicConfig(level=logging.INFO)

def inline_local_references(source_file):
    """Inline local <script src="..."> and <link rel="stylesheet" href="...">
    references into the HTML, so the ESP only has to serve a single file.
    External (http/https/protocol-relative) URLs are left untouched."""
    base_dir = os.path.dirname(source_file)

    with open(source_file, 'r', encoding='utf-8') as f:
        html = f.read()

    def is_external(url):
        return url.startswith(('http://', 'https://', '//'))

    def read_local(name):
        path = os.path.join(base_dir, name)
        with open(path, 'r', encoding='utf-8') as f:
            return f.read()

    def replace_script(match):
        src = match.group('src')
        if is_external(src):
            return match.group(0)
        logging.info('Inlining script: %s', src)
        attrs = (match.group('pre') + match.group('post')).strip()
        attrs = (' ' + attrs) if attrs else ''
        return '<script%s>\n%s\n</script>' % (attrs, read_local(src))

    html = re.sub(
        r'<script(?P<pre>[^>]*?)\s+src="(?P<src>[^"]+)"(?P<post>[^>]*)>\s*</script>',
        replace_script, html)

    def replace_link(match):
        tag = match.group(0)
        href_match = re.search(r'href="(?P<href>[^"]+)"', tag)
        if not href_match or is_external(href_match.group('href')):
            return tag
        logging.info('Inlining stylesheet: %s', href_match.group('href'))
        return '<style>\n%s\n</style>' % read_local(href_match.group('href'))

    html = re.sub(
        r'<link\s[^>]*rel="stylesheet"[^>]*>',
        replace_link, html)

    return html

def generate_gzip_hex(source_file, output_file):
    # Inline referenced local js/css files into a single merged HTML file
    merged_file = source_file + '.merged'
    with open(merged_file, 'w', encoding='utf-8', newline='\n') as f:
        f.write(inline_local_references(source_file))

    # Gzip the merged HTML file (gzip filename determines the symbol
    # names in the generated cpp file, so it must stay unchanged)
    gzip_file = source_file + '.gz'

    if os.path.exists(gzip_file):
        os.remove(gzip_file)

    if os.name == 'nt':
        subprocess.run(['7z', 'a', '-tgzip', gzip_file, merged_file], stdout=subprocess.DEVNULL)
    else:
        subprocess.run(['gzip', '-c', merged_file], stdout=open(gzip_file, 'wb'))

    os.remove(merged_file)

    if (not os.path.exists(gzip_file)):
        logging.error('Failed writing into gzip file: %s', gzip_file)
        return

    # Convert the gzip file to hex
    with open(output_file, 'w') as f:
        subprocess.run(['xxd', '-i', gzip_file], stdout=f) # '-nELEGANT_HTML' not longer supported in newer xxd versions

    # Clean up the gzip file
    os.remove(gzip_file)

def main():
    source_file = 'include/ElegantOTA.html'
    output_file = 'src/elop.cpp'
    logging.info('Generating hex file: %s -> %s', source_file, output_file)
    
    generate_gzip_hex(source_file, output_file)

if __name__ == '__main__':
    main()