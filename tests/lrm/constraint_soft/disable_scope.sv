// In std::randomize() with, disable soft discards the soft constraints before it and leaves those
// after it (18.5.13.2, 18.12.1).
module t;
  bit [1:0] x;
  bit [3:0] seen;
  int ret;
  bit failed;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (500) begin
      ret = std::randomize(x) with { soft x == 2; disable soft x; soft x != 1; };
      if (ret != 1) failed = 1;
      seen[x] = 1;
    end
    verdict("calls", !failed);
    verdict("values", seen == 4'b1101);
  end
endmodule
