// A soft constraint under a false state condition is eliminated and generates no error, so the
// division by 0 in it does no harm (18.5.12, 18.5.13).
module t;
  class C;
    rand bit [3:0] x;
    int n;
    constraint c { if (n != 0) soft x == 10 / n; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    c.n = 0;
    ret = c.randomize();
    $display("n=0: returned %0d", ret);
    c.n = 5;
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 2) other = 1;
    end
    $display("n=5: returned %0d x=%0d, other results: %0d", ret, c.x, other);
  end
endmodule
