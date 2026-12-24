// %v of a one-bit variable shows its value with strong strength.
module top;
  logic one = 1'b1;
  logic nil = 1'b0;
  initial $display("%v %v", one, nil);
endmodule
