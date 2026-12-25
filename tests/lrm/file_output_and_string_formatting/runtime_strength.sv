// %v in a format known only at run time prints the strength of the net, not only its
// value.
module runtime_strength;
  wire w;
  string fmt, s;

  assign (pull1, pull0) w = 1'b1;

  initial begin
    #1;
    fmt = "%v";
    $sformat(s, fmt, w);
    $display("[%s]", s);
  end
endmodule
