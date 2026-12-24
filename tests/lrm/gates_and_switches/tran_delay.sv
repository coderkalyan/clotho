// 28.8: tran does not accept a delay specification.
module top;
  wire a, b;
  tran #3 t1 (a, b);
endmodule
