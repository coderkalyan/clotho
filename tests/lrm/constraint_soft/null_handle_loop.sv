// In a foreach over handles, only the iteration with the null handle loses its soft constraint, with
// a warning (18.5.13, 18.5.7.1; ruling of the request on null handles).
module t;
  class H;
    bit [1:0] v;
  endclass

  class C;
    rand bit [1:0] a[3];
    H h[3];
    constraint c { foreach (h[i]) soft a[i] == h[i].v; }
  endclass

  C c;
  bit failed, wrong_kept;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.h[0] = new;
    c.h[0].v = 1;
    c.h[2] = new;
    c.h[2].v = 3;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] != 1 || c.a[2] != 3) wrong_kept = 1;
      seen[c.a[1]] = 1;
    end
    verdict("calls", !failed);
    verdict("objects", !wrong_kept);
    verdict("null", seen == 4'b1111);
  end
endmodule
