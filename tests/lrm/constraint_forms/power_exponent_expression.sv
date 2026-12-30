// An exponent that is an expression is self-determined too. In 3 bits, 7 + 1 is 0, so the
// result is 1. An 8-bit sum would give 2 ** 8, which is 0 in 8 bits (11.4.3, 11.6.1).
module t;
  class C;
    rand bit [2:0] e;
    rand bit [7:0] y;
    constraint exponent { e == 7; }
    constraint p { y == 8'd2 ** (e + 3'd1); }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, result: %0d", ok, c.y);
  end
endmodule
