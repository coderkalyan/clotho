// In std::randomize() with, a soft constraint that reads past the end of an array is discarded with a
// warning, and the one of lower priority holds (18.5.13, 18.12.1; ruling of the request on missing
// elements).
module t;
  bit [3:0] x;
  bit [3:0] m[3];
  int k, ret;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    m = '{5, 6, 7};
    k = 3;
    repeat (20) begin
      ret = std::randomize(x) with { soft x == 2; soft x == m[k]; };
      if (ret != 1) failed = 1;
      if (x != 2) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
