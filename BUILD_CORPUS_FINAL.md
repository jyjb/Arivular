# ARIVULAR — BUILD KNOWLEDGE CORPUS
## Run from: Z:\._repos\ARIVULAR\build\
## Uses ONLY arivular.exe. No porool.exe. No sorpayir.exe.

---

## STEP 1 — FIX CMakeLists.txt

Two changes only:

```cmake
# 1. Change ARIVULAR_BUILD_DEMO default ON -> OFF
option(ARIVULAR_BUILD_DEMO "Build demo executable" OFF)

# 2. Remove porool.exe and sorpayir.exe from _RUNTIME_FILES list
#    Find the _RUNTIME_FILES block and delete those two lines
```

Verify:
```powershell
Select-String -Path "CMakeLists.txt" -Pattern "porool.exe|sorpayir.exe|BUILD_DEMO"
```
`BUILD_DEMO` must show `OFF`. `porool.exe` and `sorpayir.exe` must not appear.

---

## STEP 2 — REBUILD

```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release `
  -DARIVULAR_WITH_SORPOROOL=ON `
  -DARIVULAR_WITH_ARIVUPOROOL=ON `
  -DARIVULAR_WITH_SLM=ON `
  -DARIVULAR_WITH_KANIPPU=ON `
  -DARIVULAR_WITH_MADHIPOROOL=ON `
  -DARIVULAR_WITH_AARIVAALAN=ON `
  -DARIVULAR_WITH_SORPAYIR=ON `
  -DARIVULAR_WITH_POROOL=ON `
  -DARIVULAR_BUILD_DEMO=OFF
cmake --build build --config Release
```

Verify build directory contains ONLY:
```powershell
Get-ChildItem Z:\._repos\ARIVULAR\build\ -Filter "*.exe" |
  Select-Object Name
```
Must show: `arivular.exe`, `intent_keywords_init.exe`, `test_*.exe`
Must NOT show: `porool.exe`, `sorpayir.exe`, `arivular_demo.exe`

---

## STEP 3 — FIX arivular.ocfg

```powershell
@"
(arivular-config
  (knowledge
    (root      "./knowledge")
    (dim       64)
    (hash_cap  131072)
    (vocab     "general.english"))
  (retrieval
    (top_k     10)
    (min_score 0.10)
    (max_chars 2000)
    (target    "ALL"))
  (graphs
    (knowledge  "general.english_knowledge")
    (semantics  "general.english_semantic"))
  (kannippu
    (heads       4)
    (head_dim    16)
    (max_seq_len 512)
    (arena_mb    2))
  (pipeline
    (session_strategy  "uuid")
    (max_output_chars  4096)
    (log_level         1)))
"@ | Set-Content "Z:\._repos\ARIVULAR\build\arivular.ocfg" -Encoding UTF8
```

---

## STEP 4 — DELETE OLD knowledge\ AND RECREATE

```powershell
cd Z:\._repos\ARIVULAR\build

if (Test-Path "knowledge") { Remove-Item -Recurse -Force "knowledge" }

New-Item -ItemType Directory -Force "knowledge\general"          | Out-Null
New-Item -ItemType Directory -Force "knowledge\finance"          | Out-Null
New-Item -ItemType Directory -Force "knowledge\processautomation"| Out-Null
New-Item -ItemType Directory -Force "knowledge\legal"            | Out-Null
```

Verify:
```powershell
(Test-Path "knowledge\general") -and
(Test-Path "knowledge\finance") -and
(Test-Path "knowledge\processautomation") -and
(Test-Path "knowledge\legal")
```
Must return `True`. Stop if not.

---

## STEP 5 — FIND DOCX FILES

```powershell
Get-ChildItem -Recurse C:\Users\ -Filter "*Domain_Knowledge*" |
  Select-Object FullName
```

Note the full path to each file. Use those exact paths below.
Stop if any file is missing.

---

## STEP 6 — BUILD VOCABULARY

```powershell
.\arivular.exe train vocabulary `
  -i Z:\._repos\Thiraviyan\data\training\rpa_vocabulary.csv `
  -o general.english -V
```

Verify:
```powershell
Test-Path "knowledge\general\english.ovoc"
(Get-Item "knowledge\general\english.ovoc").Length -gt 0
```
Both `True`. Stop if not.

---

## STEP 7 — BUILD KNOWLEDGE GRAPH

```powershell
.\arivular.exe train knowledge `
  -j Z:\._repos\Thiraviyan\data\training\knowledge_graph\rpa_domain_v2.json `
  -o general.english -V
```

Verify:
```powershell
Test-Path "knowledge\general\english_knowledge.ogph"
(Get-Item "knowledge\general\english_knowledge.ogph").Length -gt 0
```
Both `True`. Stop if not.

---

## STEP 8 — BUILD SEMANTIC GRAPH

```powershell
.\arivular.exe train semantic `
  -j Z:\._repos\Thiraviyan\data\training\knowledge_graph\rpa_domain_v2.json `
  -o general.english -V
```

Verify:
```powershell
Test-Path "knowledge\general\english_semantic.ogph"
(Get-Item "knowledge\general\english_semantic.ogph").Length -gt 0
```
Both `True`. Stop if not.

---

## STEP 9 — INGEST FINANCE DOMAIN

```powershell
.\arivular.exe train context `
  -f <FULL_PATH_TO_Accounts_Payable_Domain_Knowledge.docx> `
  --db finance --table apinvoiceprocessing `
  --concept ap_invoice_processing `
  --tags "accounts-payable,invoice,vendor,payment,three-way-match" `
  --importance high
```

Verify:
```powershell
Test-Path "knowledge\finance\apinvoiceprocessing.odat"
Test-Path "knowledge\finance\apinvoiceprocessing.ovec"
```
Both `True`. Stop if not.

```powershell
.\arivular.exe train context `
  -f <FULL_PATH_TO_Procurement_Domain_Knowledge.docx> `
  --db finance --table procurement `
  --concept procurement `
  --tags "procurement,purchase-order,purchase-requisition,vendor,approval" `
  --importance high
```

Verify:
```powershell
Test-Path "knowledge\finance\procurement.odat"
Test-Path "knowledge\finance\procurement.ovec"
```
Both `True`. Stop if not.

---

## STEP 10 — INGEST PROCESS AUTOMATION DOMAIN

```powershell
.\arivular.exe train context `
  -f <FULL_PATH_TO_Browser_Automation_Domain_Knowledge.docx> `
  --db processautomation --table browserautomation `
  --concept browser_automation `
  --tags "browser,automation,web,element,selector,session" `
  --importance high
```

Verify:
```powershell
Test-Path "knowledge\processautomation\browserautomation.odat"
Test-Path "knowledge\processautomation\browserautomation.ovec"
```
Both `True`. Stop if not.

---

## STEP 11 — INGEST LEGAL DOMAIN

```powershell
.\arivular.exe train context `
  -f <FULL_PATH_TO_Lease_Abstraction_Domain_Knowledge.docx> `
  --db legal --table leaseabstraction `
  --concept lease_abstraction `
  --tags "lease,abstraction,contract,landlord,tenant,clause,rent" `
  --importance high
```

Verify:
```powershell
Test-Path "knowledge\legal\leaseabstraction.odat"
Test-Path "knowledge\legal\leaseabstraction.ovec"
```
Both `True`. Stop if not.

---

## STEP 12 — VERIFY COMPLETE STRUCTURE

```powershell
Get-ChildItem -Recurse knowledge\ |
  Where-Object { -not $_.PSIsContainer } |
  Select-Object Name, Length, LastWriteTime |
  Format-Table -AutoSize
```

Required — every file must appear:
- knowledge\general\english.ovoc
- knowledge\general\english_knowledge.ogph
- knowledge\general\english_semantic.ogph
- knowledge\finance\apinvoiceprocessing.odat
- knowledge\finance\apinvoiceprocessing.ovec
- knowledge\finance\procurement.odat
- knowledge\finance\procurement.ovec
- knowledge\processautomation\browserautomation.odat
- knowledge\processautomation\browserautomation.ovec
- knowledge\legal\leaseabstraction.odat
- knowledge\legal\leaseabstraction.ovec

Stop if any file is missing.

---

## STEP 13 — E2E TEST

```powershell
.\arivular.exe
```

```
ari> What is accounts payable and what are the core entities involved in invoice processing
```

Context source must be `finance.apinvoiceprocessing`.
conf must be ≥ 0.75.

```
ari> :quit
```

---

## REPORT

```
STEP 12 file listing: <output>
E2E context source: <value>
E2E conf: <value>
```
