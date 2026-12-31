// randomize() calls pre_randomize() before it computes new values (18.6.2), so bounds that
// pre_randomize() sets apply to the same call.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8};
    int lo = 5, hi = 5, pos = 0;
    constraint c { n == q[lo:hi].sum(); }

    function void pre_randomize();
      lo = pos;
      hi = pos + 1;
      pos++;
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    repeat (3) begin
      ret = c.randomize();
      $display("[%0d:%0d] returned %0d: %0d", c.lo, c.hi, ret, c.n);
    end
  end
endmodule
