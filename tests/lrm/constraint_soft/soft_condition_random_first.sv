// A soft constraint under a random condition has the priority of its place too: the one after it
// prevails if the condition has to be true (18.5.13.1).
module t;
  class C;
    rand bit g;
    rand bit [3:0] y;
    constraint c { g -> soft y == 2; soft y == 1; g == 1; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.y != 1) other = 1;
    end
    $display("returned %0d y=%0d, other results: %0d", ret, c.y, other);
  end
endmodule
