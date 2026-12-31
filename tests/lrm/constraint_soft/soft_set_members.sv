// Each soft constraint in a constraint set is discarded on its own: those on y count although the one
// on x is contradicted. Of the two on y the later one has the higher priority (18.5.13, 18.5.13.1,
// 18.5.6).
module t;
  class C;
    rand bit [3:0] x, y;
    bit m;
    constraint c {
      if (m) soft y == 7;
      else { soft x == 1; soft y == 1; soft y == 2; }
      x == 3;
    }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 3 || c.y != 2) other = 1;
    end
    $display("returned %0d x=%0d y=%0d, other results: %0d", ret, c.x, c.y, other);
  end
endmodule
