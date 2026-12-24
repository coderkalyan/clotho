// 20.6.2, 6.19: an enum has the width of its base type, int by default.
module top;
  typedef enum {A, B} plain_t;
  typedef enum logic [2:0] {C, D} based_t;
  based_t e;
  initial begin
    $display("default base %0d", $bits(plain_t));
    $display("explicit base %0d", $bits(e));
    $display("named constant %0d", $bits(D));
  end
endmodule
