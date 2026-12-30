// Each call decides whether the base or the exponent is random, and solves for it from the
// values that the other operand and the result have at the call (18.3, 18.8, 18.11).
module t;
  class C;
    rand bit [3:0] b, e;
    bit [15:0] y;
    constraint p { y == b ** e; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;

    c.e = 3;
    c.y = 125;
    ok = c.randomize(b);
    $display("base random: %0d, %0d ** %0d == %0d", ok, c.b, c.e, c.y);

    c.b = 3;
    c.y = 81;
    ok = c.randomize(e);
    $display("exponent random: %0d, %0d ** %0d == %0d", ok, c.b, c.e, c.y);

    c.b.rand_mode(0);
    c.b = 7;
    c.y = 49;
    ok = c.randomize();
    $display("base inactive: %0d, %0d ** %0d == %0d", ok, c.b, c.e, c.y);
  end
endmodule
