// Too many arguments for the format: a warning, and execution continues. The arguments
// that have a format specification are formatted; what becomes of the extra one is not
// printed, because the LRM does not say.
module sformat_too_many;
  string fmt, s;
  int n;

  initial begin
    #1 n = int'($time);
    fmt = "v";
    repeat (n) fmt = {fmt, " %0d"};
    $sformat(s, fmt, 1, 2);
    $display("starts with v 1: %b", s.substr(0, 2) == "v 1");
  end
endmodule
