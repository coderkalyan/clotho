// If the arguments of randomize() leave x out, the dist only checks its value: it is true for a
// value of nonzero weight and false for all others (18.5.3, 18.11, 18.11.1).
module t;
  class C;
    rand bit [2:0] x, y;
    constraint c { x dist {0 := 1, [1:3] := 0, 5 := 2}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize(null);
    $display("null, x=5: returned %0d", ret);
    c.x = 2;
    ret = c.randomize(null);
    $display("null, x=2: returned %0d", ret);
    c.x = 7;
    ret = c.randomize(null);
    $display("null, x=7: returned %0d", ret);
    c.x = 5;
    ret = c.randomize(y);
    $display("y: returned %0d x=%0d", ret, c.x);
    c.x = 2;
    ret = c.randomize(y);
    $display("y: returned %0d x=%0d", ret, c.x);
  end
endmodule
