// 6.19: a value reached by increment may not repeat a given one (a and c are both 1).
module top;
  enum {a = 1, b = 0, c} alphabet;
  initial $display("done");
endmodule
