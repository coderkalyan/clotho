// randomize(null) does not fail for soft constraints that the current values make false, whether plain,
// a dist, under a condition or in a contained object. It does for a hard one (18.11.1, 18.5.13;
// question 5 of soft-details).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { soft v == 7; }
  endclass

  class C;
    rand bit [3:0] x;
    rand Inner inner;
    bit m;
    constraint c {
      x < 8;
      soft x == 5;
      soft x dist {1, 2};
      if (m) soft x == 6;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.inner = new;
    c.m = 1;
    c.x = 3;
    ret = c.randomize(null);
    $display("soft is false: returned %0d x=%0d v=%0d", ret, c.x, c.inner.v);
    c.x = 9;
    ret = c.randomize(null);
    $display("hard is false: returned %0d x=%0d v=%0d", ret, c.x, c.inner.v);
  end
endmodule
