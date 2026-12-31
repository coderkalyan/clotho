// A soft constraint that the value of an inactive variable makes false is discarded and does not
// make the call fail. One that links it to an active variable holds (18.5.13, 18.8).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { soft y == x; soft x == 3; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    c.x = 5;
    c.x.rand_mode(0);
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 5 || c.y != 5) other = 1;
    end
    $display("returned %0d x=%0d y=%0d, other results: %0d", ret, c.x, c.y, other);
  end
endmodule
