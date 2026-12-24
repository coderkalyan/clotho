// 24.3: a top-level program that is not instantiated is implicitly instantiated
// even if it has ports.
module top;
endmodule

program p(input logic a);
  initial $display("%m ran");
endprogram
