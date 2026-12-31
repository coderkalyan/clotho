// A soft dist is discarded if its variable is inactive and holds a value outside the set. The call
// succeeds, and the other soft constraint holds (18.5.13, 18.8; question 3 of dist-details).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { soft y == 4; soft x dist {0 := 1, 1 := 1}; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    c.x = 2;
    c.x.rand_mode(0);
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 2 || c.y != 4) other = 1;
    end
    $display("returned %0d x=%0d y=%0d, other results: %0d", ret, c.x, c.y, other);
  end
endmodule
