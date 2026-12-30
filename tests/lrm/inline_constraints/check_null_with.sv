// randomize(null) with checks the current values against the class and the inline block, and
// changes nothing (18.7, 18.11.1).
module t;
  class C;
    rand bit [15:0] x, y;
    constraint order { x < y; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 10;
    c.y = 20;
    ret = c.randomize(null) with { y == 20; };
    $display("both hold: %0d, %0d %0d", ret, c.x, c.y);
    ret = c.randomize(null) with { y == 21; };
    $display("inline block violated: %0d, %0d %0d", ret, c.x, c.y);
    c.x = 30;
    ret = c.randomize(null) with { y == 20; };
    $display("class violated: %0d, %0d %0d", ret, c.x, c.y);
  end
endmodule
