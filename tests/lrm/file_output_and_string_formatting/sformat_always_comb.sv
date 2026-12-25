// always_comb is sensitive to the arguments of $sformat, and the format is one of them.
module sformat_always_comb;
  string fmt = "n=%0d";
  int n = 1;
  string s;

  always_comb $sformat(s, fmt, n);

  initial begin
    #1 $display("start %s", s);
    n = 2;
    #1 $display("argument %s", s);
    fmt = "m=%0d";
    #1 $display("format %s", s);
  end
endmodule
