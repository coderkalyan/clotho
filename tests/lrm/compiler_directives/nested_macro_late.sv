// A macro used in the text or in a default of another macro is substituted when
// the outer macro is used, not when it is defined (22.5.1).
`define OUTER (`INNER * 10)
`define WITH_DEFAULT(a=`INNER) (a + 100)
module t;
  initial begin
`define INNER 1
    $display("%0d %0d", `OUTER, `WITH_DEFAULT());
`define INNER 2
    $display("%0d %0d", `OUTER, `WITH_DEFAULT());
  end
endmodule
