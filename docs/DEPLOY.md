# Put 4D CASE HYBRID X online

This folder is the whole repository. `index.html` and the folders of the website are at the top, the source of the four apps is beside them. Nothing has to be built.

| Address | What people see |
| --- | --- |
| https://4d.case.13studio.co | the website, with the section **Download** |
| https://13studio-sudo.github.io/4d.case/ | the same website. As soon as the domain below is set, GitHub sends visitors from here to `4d.case.13studio.co` |
| https://github.com/13studio-sudo/4d.case | the repository with every file |

One repository has one website, so the first two addresses cannot show two different pages. Both lead to the downloads: add `#download` to the address to open that section at once.

## First time, in this order

1. **Create the repository** `4d.case` in the account `13studio-sudo`: public, and empty, without a README, a license or a .gitignore. All links go to that name.
2. **Push this folder** to the branch `main`. The upload page of GitHub takes only 100 files at a time and no file over 25 MiB, so use Git or GitHub Desktop. In this folder:

   ```
   git init -b main
   git add .
   git commit -m "4D CASE HYBRID X"
   git remote add origin https://github.com/13studio-sudo/4d.case.git
   git push -u origin main
   ```

3. **DNS of 13studio.co:** add one record. The other records of the domain stay as they are.

   | Type | Host | Value |
   | --- | --- | --- |
   | CNAME | `4d.case` | `13studio-sudo.github.io` |

4. **Settings > Pages > Build and deployment:** Source **Deploy from a branch**, branch **main**, folder **/ (root)**, Save.
5. **Settings > Pages > Custom domain:** enter `4d.case.13studio.co` and press Save.
6. When the DNS check is green, tick **Enforce HTTPS**. The certificate can take up to a day.

Recommended, so that nobody else can claim the domain: in the account settings, **Pages > Add a domain**, enter `13studio.co`, and add the TXT record GitHub shows to the DNS.

Leave the files `CNAME` and `.nojekyll` in the top folder. The first one holds the domain, the second one tells GitHub to publish the files as they are.

## Size, and the limits of GitHub

| | This repository | GitHub (December 2026) |
| --- | --- | --- |
| Largest file | 90 MiB, `code/parts/NAUTILUS_step.zip` | 100 MiB with Git, 25 MiB on the upload page |
| All files | about 670 MB | 1 GB for a Pages site, 2 GB for one push |
| Traffic | | 100 GB in a month, a soft limit |

Git warns about the two files over 50 MiB (the STEP files of NAUTILUS and MANTA RC). That is only a warning, and the push goes through. Git LFS is not needed.

Every new version of a large file stays in the history of the repository. GitHub recommends to keep a repository under 1 GB, and strongly under 5 GB, so change the large files only when they really changed.

Sources: [Pages limits](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits), [large files](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github), [repository limits](https://docs.github.com/en/repositories/creating-and-managing-repositories/repository-limits).

## The films

All films play from YouTube, after a click. Every project has one film there, and every figure plays only its own section of it. The six links stand in one list of the workspace, `sys/website/youtube_links.json`, the times of the sections in `sys/films/youtube_sections.json`. A film without a link shows its still picture and "Film follows on YouTube".

To look at the site before it is online, double-click `preview_website.cmd`. It shows the site at `http://localhost:4173` with all films and 3D models, on this computer only, and installs nothing. Close its window to stop it.

Opening `index.html` as a file works for text and pictures. YouTube refuses to play inside a page that has no web address (its error 153), so a film then shows a short note, and the 3D models need the preview as well.
