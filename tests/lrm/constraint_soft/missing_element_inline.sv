// An inline soft constraint that reads past the end of an array of the caller is discarded with a
// warning, and the soft constraint of the class holds (18.5.13, 18.7; ruling of the request on
// missing elements).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { soft x == 2; }
  endclass

  C c;
  bit [3:0] m[3];
  int k;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    m = '{5, 6, 7};
    k = 3;
    repeat (20) begin
      if ((c.randomize() with { soft x == m[k]; }) != 1) failed = 1;
      if (c.x != 2) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
