// An inline constraint, soft or hard, prevails over the soft constraints of the class. An inline
// soft constraint is discarded if a hard constraint of the class contradicts it. All that lasts
// for one call (18.5.13.1, 18.7).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x < 4; soft x == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { soft x == 2; };
    $display("inline soft: returned %0d x=%0d", ret, c.x);
    ret = c.randomize() with { x == 3; };
    $display("inline hard: returned %0d x=%0d", ret, c.x);
    ret = c.randomize() with { soft x == 7; };
    $display("inline soft against hard: returned %0d x=%0d", ret, c.x);
    ret = c.randomize();
    $display("plain: returned %0d x=%0d", ret, c.x);
  end
endmodule
