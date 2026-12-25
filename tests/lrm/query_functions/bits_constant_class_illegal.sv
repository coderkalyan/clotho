// 20.6.2: $bits of a class handle is not valid at elaboration.
class B;
  int a;
endclass

module top;
  B h;
  localparam int N = $bits(h);
endmodule
