// With a format known only at run time, an argument keeps its sign, its width and its
// x bits.
module runtime_argument_types;
  string fmt, s;
  logic signed [7:0] negative;
  logic [71:0] wide;
  logic [3:0] digit;
  logic [7:0] unknown;

  initial begin
    negative = -5;
    wide = 72'h12_3456789a_bcdef012;
    digit = 'x;
    unknown = 'x;
    fmt = "%0d";
    $sformat(s, fmt, negative);
    $display("signed [%s]", s);
    fmt = "%h";
    $sformat(s, fmt, wide);
    $display("72 bits [%s]", s);
    $sformat(s, fmt, digit);
    $display("x digit [%s]", s);
    fmt = "%d";
    $sformat(s, fmt, unknown);
    $display("x decimal [%s]", s);
  end
endmodule
