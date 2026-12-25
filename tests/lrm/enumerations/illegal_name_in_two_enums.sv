// 6.19: two enumerations in one scope may not contain the same name, even with one value.
module top;
  enum {A, B} v;
  enum {A, C} w;
  initial $display("done");
endmodule
