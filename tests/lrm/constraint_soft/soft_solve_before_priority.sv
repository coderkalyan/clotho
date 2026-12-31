// An ordering does not change which soft constraint prevails: the later one on y does, although x is
// solved first (18.5.13.1, 18.5.9).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { soft x == 1; soft y == 2; x == y; }
    constraint order { solve x before y; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
