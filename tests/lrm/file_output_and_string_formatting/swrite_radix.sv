// The b, h and o forms of $swrite set the format of an argument that has no format
// specification. The plain form uses decimal.
module swrite_radix;
  string s;
  logic [7:0] v;

  initial begin
    v = 8'd10;
    $swrite(s, v);
    $display("[%s]", s);
    $swriteb(s, v);
    $display("[%s]", s);
    $swriteh(s, v);
    $display("[%s]", s);
    $swriteo(s, v);
    $display("[%s]", s);
  end
endmodule
