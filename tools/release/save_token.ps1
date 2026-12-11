# 把剪贴板里的发布仓库令牌存进用户环境变量 ONEDESK_RELEASE_READ_TOKEN（换个名字，旧命令覆盖不到）。
# 只在剪贴板里确实是令牌（github_pat_ 开头）时才存，否则什么都不改；存完清空剪贴板。不显示令牌内容。
Read-Host '去 GitHub 点令牌旁边的复制图标，复制好回到这里直接按回车（不要粘贴）' | Out-Null
$v = (Get-Clipboard | Out-String).Trim()
if ($v -match '^github_pat_\w{60,}$') {
    [Environment]::SetEnvironmentVariable('ONEDESK_RELEASE_READ_TOKEN', $v, 'User')
    Set-Clipboard -Value ' '
    '已存，长度：' + $v.Length + '。可以关掉这个窗口了。'
} else {
    '剪贴板里不是令牌（长度 ' + $v.Length + '），什么都没改。'
}
Remove-Variable v
