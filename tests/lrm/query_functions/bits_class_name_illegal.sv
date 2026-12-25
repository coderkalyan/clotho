// 20.6.2: a class name is a dynamically sized data type identifier.
class B;
  int a;
endclass

module top;
  initial $display("%0d", $bits(B));
endmodule
