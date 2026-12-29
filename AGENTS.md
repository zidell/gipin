# 프로젝트 지침

## 수정 후 커밋·푸시·리빌드·배포

- 모든 변경은 로컬 검증 후 **별도 요청이나 재확인 없이 커밋하고 `main`에 push해 배포까지 끝낸다.** 전역의 "요청할 때만 push" 규칙보다 이 절차가 우선한다.
- 원격이 앞서면 `git pull --rebase` 후 다시 push한다. force push는 하지 않는다.
- 로컬 설치본도 다시 빌드한다. Linux는 `./install.sh`, macOS·Windows는 README의 빌드 절차를 따른다. 핀은 캡처할 때마다 새로 실행되므로 재시작은 필요 없다.
- `.github/workflows/release.yml`이 끝날 때까지 확인한다. GitHub Release에 Windows ZIP, macOS ZIP, Linux 소스 압축, `SHA256SUMS`가 올라갔는지 확인해 보고한다. 문서(`*.md`)나 랜딩 페이지만 바꾼 push는 릴리스하지 않는다.
- 랜딩 페이지(https://zidell.github.io/gipin/)는 `docs/index.html`이며 `main`의 `/docs`가 GitHub Pages로 게시된다. 기능·다운로드 파일·조작법이 바뀌면 함께 고치고 게시 결과를 확인한다.
