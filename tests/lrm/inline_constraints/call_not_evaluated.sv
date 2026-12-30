// A call in an operand that &&, || or ?: does not evaluate is not made, so its object does
// not change (11.3.5, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C a, b;
  bit on = 1;
  bit off = 0;
  int ret;

  initial begin
    a = new;
    b = new;
    a.x = 5;
    b.x = 6;
    ret = off && a.randomize() with { x == 100; };
    $display("&&: %0d, %0d", ret, a.x);
    ret = on || a.randomize() with { x == 100; };
    $display("||: %0d, %0d", ret, a.x);
    ret = off ? a.randomize() with { x == 100; } : b.randomize() with { x == 200; };
    $display("?: %0d, %0d %0d", ret, a.x, b.x);
  end
endmodule
