// A variable declared with a type reference needs the var keyword.
module top;
  int a;
  type(a) b;
  initial $display("done");
endmodule
