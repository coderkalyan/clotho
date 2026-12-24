// 6.20.1: .W() assigns nothing, so a parameter without a default still has no value.
module m #(parameter int W);
endmodule
module top;
  m #(.W()) u();
endmodule
