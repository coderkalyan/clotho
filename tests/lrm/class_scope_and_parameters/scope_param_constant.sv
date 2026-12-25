// 8.23: a class-scoped parameter or local parameter is a constant expression.
class Cfg;
  parameter int W = 6;
  localparam int D = W / 2;
  typedef enum {A = 2, B = 5} e_t;
endclass

module sub #(int P = 0);
  initial #2 $display("override %0d", P);
endmodule

module t;
  logic [Cfg::W-1:0] v;
  int arr [Cfg::D];
  localparam int L = Cfg::B + 1;
  sub #(Cfg::W) s();
  if (Cfg::D == 3) begin : g
    initial #3 $display("generate taken");
  end
  initial begin
    #1;
    $display("range %0d", $bits(v));
    $display("dimension %0d", $size(arr));
    $display("enum constant %0d", L);
  end
endmodule
