// `__LINE__ is the number of the input line as a decimal number (22.13). Every
// line counts, also those in comments, ignored blocks, definitions and usages.
`define TWO 1 \
  + 1
`define ADD(x, y) (x + y)
module t;
  int v;
  initial begin
    $display("%0d", `__LINE__);
    /* a comment
       over lines */
    $display("%0d", `__LINE__);
`ifdef NONE
    ignored
`endif
    $display("%0d", `__LINE__);
    v = `ADD(1,
             `TWO);
    $display("%0d", `__LINE__);
    $display("a\
b");
    $display("%0d", `__LINE__ + 100);
  end
endmodule
