# IKP Projekat 15 - TCP integracioni test
# Pokrenuti dok server slusa na 127.0.0.1:54000.
# Windows PowerShell 5.1+ / PowerShell 7+
$ErrorActionPreference = 'Stop'

function Read-Exact {
    param(
        [System.IO.Stream]$Stream,
        [int]$Count
    )
    if ($Count -lt 0) { throw 'Negativna duzina citanja.' }
    [byte[]]$data = [byte[]]::new($Count)
    $offset = 0
    while ($offset -lt $Count) {
        $n = $Stream.Read($data, $offset, $Count - $offset)
        if ($n -le 0) { throw 'TCP veza je zatvorena tokom citanja.' }
        $offset += $n
    }
    return ,$data
}

function Read-U16 {
    param([byte[]]$Data, [int]$Offset)
    if ($Offset -lt 0 -or ($Offset + 2) -gt $Data.Length) {
        throw 'Premali payload za U16.'
    }
    return (([int]$Data[$Offset] -shl 8) -bor [int]$Data[$Offset + 1])
}

function Read-U32 {
    param([byte[]]$Data, [int]$Offset)
    if ($Offset -lt 0 -or ($Offset + 4) -gt $Data.Length) {
        throw 'Premali payload za U32.'
    }
    return ([uint32]((([uint32]$Data[$Offset] -shl 24) -bor
                       ([uint32]$Data[$Offset + 1] -shl 16) -bor
                       ([uint32]$Data[$Offset + 2] -shl 8) -bor
                       [uint32]$Data[$Offset + 3])))
}

function Read-Frame {
    param([System.IO.Stream]$Stream)
    [byte[]]$header = Read-Exact -Stream $Stream -Count 12
    $type = Read-U16 -Data $header -Offset 0
    $version = Read-U16 -Data $header -Offset 2
    $length = Read-U32 -Data $header -Offset 4
    $requestId = Read-U32 -Data $header -Offset 8
    if ($version -ne 1) { throw "Pogresna verzija protokola: $version" }
    if ($length -gt 4084) { throw "Prevelik payload: $length" }
    [byte[]]$payload = Read-Exact -Stream $Stream -Count ([int]$length)
    return [pscustomobject]@{
        Type = $type
        RequestId = $requestId
        Payload = $payload
    }
}

function Send-Bytes {
    param([System.IO.Stream]$Stream, [byte[]]$Bytes)
    $Stream.Write($Bytes, 0, $Bytes.Length)
}

function Expect-Response {
    param([System.IO.Stream]$Stream, [int]$Operation, [uint32]$RequestId, [string]$Label)
    $response = Read-Frame -Stream $Stream
    if ($response.Type -ne 100 -or $response.RequestId -ne $RequestId) {
        throw "$Label - ocekivan RESPONSE (tip 100, ID $RequestId), dobijen tip $($response.Type), ID $($response.RequestId)"
    }
    if ($response.Payload.Length -lt 4) {
        throw "$Label - premali RESPONSE payload"
    }
    $actualOp = Read-U16 -Data $response.Payload -Offset 0
    $status = Read-U16 -Data $response.Payload -Offset 2
    Write-Host "[RESPONSE] $Label | operation=$actualOp status=$status requestId=$($response.RequestId)"
    if ($actualOp -ne $Operation -or $status -ne 0) {
        throw "$Label - neispravna operacija ili status (ocekuje se $Operation, OK=0)"
    }
    return $response
}

function Expect-Notify {
    param([System.IO.Stream]$Stream, [string]$Label)
    $notify = Read-Frame -Stream $Stream
    if ($notify.Type -ne 101 -or $notify.RequestId -ne 0) {
        throw "$Label - ocekivan CONSENSUS_NOTIFY (101, requestId=0), dobijen tip $($notify.Type)"
    }
    $count = Read-U16 -Data $notify.Payload -Offset 0
    if ($count -ne 2 -or $notify.Payload.Length -ne (2 + 4 * $count)) {
        throw "$Label - broj konsenzusnih termina nije 2"
    }
    $first = Read-U32 -Data $notify.Payload -Offset 2
    $second = Read-U32 -Data $notify.Payload -Offset 6
    Write-Host "[NOTIFY]   $Label | termini=$first,$second"
    if ($first -ne 5 -or $second -ne 7) {
        throw "$Label - ocekivani termini su 5 i 7"
    }
}

$ana = $null
$marko = $null
try {
    Write-Host 'Povezivanje na 127.0.0.1:54000 ...'
    $ana = [System.Net.Sockets.TcpClient]::new('127.0.0.1', 54000)
    $a = $ana.GetStream()
    $a.ReadTimeout = 5000
    $a.WriteTimeout = 5000

    # CONNECT GrupaA / Ana, requestId 1
    [byte[]]$connectAna = @(0,1,0,1,0,0,0,13,0,0,0,1, 0,6,71,114,117,112,97,65, 0,3,65,110,97)
    Send-Bytes -Stream $a -Bytes $connectAna
    $null = Expect-Response -Stream $a -Operation 1 -RequestId 1 -Label 'Ana CONNECT'

    # ADD Marko, requestId 2
    [byte[]]$addMarko = @(0,4,0,1,0,0,0,7,0,0,0,2, 0,5,77,97,114,107,111)
    Send-Bytes -Stream $a -Bytes $addMarko
    $null = Expect-Response -Stream $a -Operation 4 -RequestId 2 -Label 'Ana ADD Marko'

    $marko = [System.Net.Sockets.TcpClient]::new('127.0.0.1', 54000)
    $m = $marko.GetStream()
    $m.ReadTimeout = 5000
    $m.WriteTimeout = 5000

    # CONNECT GrupaA / Marko, requestId 1
    [byte[]]$connectMarko = @(0,1,0,1,0,0,0,15,0,0,0,1, 0,6,71,114,117,112,97,65, 0,5,77,97,114,107,111)
    Send-Bytes -Stream $m -Bytes $connectMarko
    $null = Expect-Response -Stream $m -Operation 1 -RequestId 1 -Label 'Marko CONNECT'

    # SEND_TERMS [5,7] (Ana, requestId 3)
    [byte[]]$termsAna = @(0,2,0,1,0,0,0,10,0,0,0,3, 0,2,0,0,0,5,0,0,0,7)
    Send-Bytes -Stream $a -Bytes $termsAna
    $null = Expect-Response -Stream $a -Operation 2 -RequestId 3 -Label 'Ana SEND_TERMS'

    # SEND_TERMS [5,7] (Marko, requestId 2)
    [byte[]]$termsMarko = @(0,2,0,1,0,0,0,10,0,0,0,2, 0,2,0,0,0,5,0,0,0,7)
    Send-Bytes -Stream $m -Bytes $termsMarko
    $null = Expect-Response -Stream $m -Operation 2 -RequestId 2 -Label 'Marko SEND_TERMS'

    Expect-Notify -Stream $a -Label 'Ana CONSENSUS_NOTIFY'
    Expect-Notify -Stream $m -Label 'Marko CONSENSUS_NOTIFY'

    # GET_BEST_TERMS (Ana, requestId 4)
    [byte[]]$best = @(0,3,0,1,0,0,0,0,0,0,0,4)
    Send-Bytes -Stream $a -Bytes $best
    $result = Expect-Response -Stream $a -Operation 3 -RequestId 4 -Label 'Ana GET_BEST_TERMS'
    if ($result.Payload.Length -ne 18) { throw 'GET_BEST_TERMS: neispravna duzina.' }
    $maxVotes = Read-U32 -Data $result.Payload -Offset 4
    $bestCount = Read-U16 -Data $result.Payload -Offset 8
    $term1 = Read-U32 -Data $result.Payload -Offset 10
    $term2 = Read-U32 -Data $result.Payload -Offset 14
    Write-Host "[BEST]     maxVotes=$maxVotes | count=$bestCount | termini=$term1,$term2"
    if ($maxVotes -ne 2 -or $bestCount -ne 2 -or $term1 -ne 5 -or $term2 -ne 7) {
        throw 'GET_BEST_TERMS nije vratio ocekivani rezultat.'
    }

    Write-Host ''
    Write-Host 'TEST USPESNO ZAVRSEN - SVE PROVERE SU PROSLE.' -ForegroundColor Green
}
catch {
    Write-Host ''
    Write-Host 'TEST NIJE PROSAO:' -ForegroundColor Red
    Write-Host $_.Exception.Message -ForegroundColor Red
    Write-Host 'Posalji i ispis servera da pronadjemo uzrok.'
    exit 1
}
finally {
    if ($null -ne $marko) { $marko.Close() }
    if ($null -ne $ana) { $ana.Close() }
}
