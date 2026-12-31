// A soft constraint is discarded for one call only. It holds again once the block that contradicts
// it is inactive (18.5.13, 18.9).
module t;
  class C;
    rand bit [3:0] x;
    constraint value { soft x == 2; }
    constraint limit { x > 4; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    ret = c.randomize();
    $display("limit on: returned %0d, x > 4: %0d", ret, c.x > 4);
    c.limit.constraint_mode(0);
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 2) other = 1;
    end
    $display("limit off: returned %0d x=%0d, other results: %0d", ret, c.x, other);
  end
endmodule
