// A macro used in macro text is replaced after the outer macro is substituted
// (22.5.1), so `` can put its name together first.
`define OP_add 7
`define CALL(n) `OP_``n
module t;
  initial $display("%0d", `CALL(add));
endmodule
