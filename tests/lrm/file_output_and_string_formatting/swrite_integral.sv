// An integral output variable gets the string right-justified: zeros fill a wider
// variable on the left, and a narrower one loses the leftmost bits. The variable can
// be wider than 64 bits.
module swrite_integral;
  logic [31:0] exact;
  logic [47:0] wide;
  logic [15:0] narrow;
  logic [11:0] part;
  logic [103:0] over;
  logic [79:0] cut;

  initial begin
    wide = '1;
    over = '1;
    $swrite(exact, "n=%0d", 12);
    $swrite(wide, "n=%0d", 12);
    $swrite(narrow, "n=%0d", 12);
    $swrite(part, "n=%0d", 12);
    $swrite(over, "Hello %s", "world");
    $swrite(cut, "Hello %s", "world");
    $display("exact %h", exact);
    $display("wide %h", wide);
    $display("narrow %h", narrow);
    $display("part %h", part);
    $display("104 bits %h", over);
    $display("80 bits %h", cut);
  end
endmodule
