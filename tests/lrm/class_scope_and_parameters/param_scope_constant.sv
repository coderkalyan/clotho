// 8.23, 8.25.1: a parameter of a specialization is a constant expression, whether the
// prefix is written out, a typedef or a type parameter.
class P #(int W = 2);
  localparam int D = W * 2;
endclass

class Box #(type T = P#());
  bit [T::W-1:0] v;
endclass

module sub #(int N = 0);
  initial #2 $display("module override %0d", N);
endmodule

module t;
  typedef P#(5) P5;
  logic [P#(9)::W-1:0] a;
  int b [P5::W];
  bit c [P#()::D];
  sub #(P#(3)::D) s();
  Box#(P#(7)) x = new;
  initial begin
    #1;
    $display("packed range %0d", $bits(a));
    $display("typedef prefix %0d", $size(b));
    $display("local parameter %0d", $size(c));
    $display("type parameter prefix %0d", $bits(x.v));
  end
endmodule
