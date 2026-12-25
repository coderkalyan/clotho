// Macro text may mix `" and ". Only the first allows substitution (22.5.1).
`define BOTH(x) $display(`"x`", "-x-", `"x`")
module t;
  initial `BOTH(value);
endmodule
