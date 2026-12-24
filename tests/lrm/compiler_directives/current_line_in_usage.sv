// In a usage over several lines, `__LINE__ in the macro text gives the line where
// the usage ends, and `__LINE__ in an argument its own line (22.13, 22.2, 5.6.4).
`define SHOW(x) $display("text %0d, argument %0d", `__LINE__, x)
module t;
  initial
    `SHOW(
      `__LINE__
    );
endmodule
