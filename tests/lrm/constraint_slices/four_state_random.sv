// The random elements of a slice get new, known values (18.3, 18.4), so x values that they hold
// before the call are no error.
module t;
  class C;
    rand logic [3:0] q[$] = {4'bxxxx, 4'bxxxx, 4'bxxxx};
    int lo = 0, hi = 1;
    constraint c { q[lo:hi].and() == 4'hF; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %b %b, x in q[2] %0d", ret, c.q[0], c.q[1], $isunknown(c.q[2]));
  end
endmodule
