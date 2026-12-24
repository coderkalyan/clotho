// The result of a format known only at run time goes into an integral variable by the rules
// for string literals too: right-justified, filled with zeros, cut on the left.
module runtime_integral_destination;
  logic [31:0] wide;
  logic [15:0] narrow;
  string fmt;

  initial begin
    fmt = "ab%0d";
    wide = '1;
    $sformat(wide, fmt, 7);
    $display("wide %h", wide);
    $sformat(narrow, fmt, 7);
    $display("narrow %h", narrow);
  end
endmodule
