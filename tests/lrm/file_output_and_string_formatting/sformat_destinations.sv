// $sformat assigns a string or an integral variable by the rules for string literals,
// as $swrite does.
module sformat_destinations;
  string s;
  logic [47:0] wide;
  logic [15:0] narrow;

  initial begin
    s = "a longer previous value";
    wide = '1;
    $sformat(s, "n=%0d", 12);
    $sformat(wide, "n=%0d", 12);
    $sformat(narrow, "n=%0d", 12);
    $display("[%s]", s);
    $display("wide %h", wide);
    $display("narrow %h", narrow);
  end
endmodule
