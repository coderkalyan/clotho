// 6.19: for a signed base a value is an error if a discarded bit differs from the sign bit of
// the result, though every discarded bit is zero.
module top;
  enum byte {A, B = 128} v;
  initial $display("done");
endmodule
