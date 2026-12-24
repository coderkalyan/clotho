// Too few arguments for the format: a warning, and execution continues. The format is
// put together at run time, so the mismatch cannot be a compile-time error. The result
// itself is not printed: the LRM does not give it.
module sformat_too_few;
  string fmt, s;
  int n;

  initial begin
    #1 n = int'($time) + 1;
    fmt = "v";
    repeat (n) fmt = {fmt, " %0d"};
    $display("before");
    $sformat(s, fmt, 1);
    $display("after");
  end
endmodule
