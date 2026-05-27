(flag-registry
  (version 1 0)
  (flags-bits 64)

  ; ==========================================================================
  ; DOMAIN FLAGS (bits 0-15)
  ; ==========================================================================

  (domain
    (def domain_general
      0x0000000000000000
      (category subject)
      (description "Unclassified / no domain"))

    (def domain_food
      0x0000000000000001
      (category subject)
      (description "Food and nutrition"))

    (def domain_technology
      0x0000000000000002
      (category subject)
      (description "Technology and computing"))

    (def domain_science
      0x0000000000000004
      (category subject)
      (description "Natural and physical sciences"))

    (def domain_mathematics
      0x0000000000000008
      (category subject)
      (description "Mathematics and logic"))

    (def domain_language
      0x0000000000000010
      (category subject)
      (description "Linguistics and natural language"))

    (def domain_arts
      0x0000000000000020
      (category subject)
      (description "Arts and creative works"))

    (def domain_history
      0x0000000000000040
      (category subject)
      (description "History and events"))

    (def domain_geography
      0x0000000000000080
      (category subject)
      (description "Geography and places"))

    (def domain_medical
      0x0000000000000100
      (category subject)
      (description "Medicine and health"))

    (def domain_law
      0x0000000000000200
      (category subject)
      (description "Law and legal systems"))

    (def domain_business
      0x0000000000000400
      (category subject)
      (description "Business and economics"))

    (def domain_nature
      0x0000000000000800
      (category subject)
      (description "Nature and environment"))

    (def domain_sports
      0x0000000000001000
      (category subject)
      (description "Sports and physical activity"))

    (def domain_religion
      0x0000000000002000
      (category subject)
      (description "Religion and philosophy"))

    (def domain_politics
      0x0000000000004000
      (category subject)
      (description "Politics and governance")))

  ; ==========================================================================
  ; EXTENDED DOMAIN FLAGS (bits 16-31)
  ; ==========================================================================

  (domain-extended
    (def xdomain_automation
      0x0000000000010000
      (category subject)
      (description "Automation, RPA, and workflows"))

    (def xdomain_physics
      0x0000000000020000
      (category subject)
      (description "Physics and physical sciences"))

    (def xdomain_chemistry
      0x0000000000040000
      (category subject)
      (description "Chemistry and materials"))

    (def xdomain_computing
      0x0000000000080000
      (category subject)
      (description "Computer science and software"))

    (def xdomain_linguistics
      0x0000000000100000
      (category subject)
      (description "Formal linguistics and grammar")))

  ; ==========================================================================
  ; INTENT FLAGS (bits 32-39)
  ; ==========================================================================

  (intent
    (def intent_command
      0x0000000100000000
      (category intent)
      (weight 9)
      (description "Imperative task-execution verb"))

    (def intent_question
      0x0000000200000000
      (category intent)
      (weight 9)
      (description "Information-request marker"))

    (def intent_clarify
      0x0000000400000000
      (category intent)
      (weight 8)
      (description "Clarification or elaboration request"))

    (def intent_greeting
      0x0000000800000000
      (category intent)
      (weight 10)
      (description "Greeting or salutation marker"))

    (def intent_confirm
      0x0000001000000000
      (category intent)
      (weight 7)
      (description "Affirmation or confirmation")))

  ; ==========================================================================
  ; RESERVED FLAGS (bits 40-63)
  ; ==========================================================================

  ; Suggested future layers:
  ;
  ;   sentiment
  ;   urgency
  ;   safety
  ;   permissions
  ;   modality
  ;   confidence
  ;   temporal
  ;   memory-policy
  ;   execution-risk
  ;   workflow-state
  ;
  ; Example future allocation:
  ;
  ;   40-43 -> sentiment
  ;   44-47 -> urgency
  ;   48-51 -> safety
  ;   52-55 -> temporal
  ;   56-63 -> system/internal

)