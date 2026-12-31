// With an array as the argument of std::randomize(), a foreach makes one soft constraint for each
// element, and only the contradicted one is discarded (18.5.13, 18.12.1).
module t;
  bit [3:0] a[3];
  int ret;
  bit failed, wrong_hard, wrong_soft;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (20) begin
      ret = std::randomize(a) with {
        foreach (a[i]) soft a[i] == i + 1;
        a[1] == 0;
      };
      if (ret != 1) failed = 1;
      if (a[1] != 0) wrong_hard = 1;
      if (a[0] != 1 || a[2] != 3) wrong_soft = 1;
    end
    verdict("calls", !failed);
    verdict("contradicted element", !wrong_hard);
    verdict("other elements", !wrong_soft);
  end
endmodule
