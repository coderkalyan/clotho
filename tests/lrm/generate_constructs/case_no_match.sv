// 27.5: a case-generate with no matching alternative and no default selects no block.
module top;
  localparam P = 5;
  case (P)
    0: initial $display("zero");
    1: initial $display("one");
  endcase
  initial #1 $display("done");
endmodule
