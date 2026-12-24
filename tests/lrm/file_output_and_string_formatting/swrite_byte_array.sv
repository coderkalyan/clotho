// An unpacked array of byte gets the string left-justified, unlike an integral
// variable: a longer array is filled with zeros after the text, and a shorter one loses
// the last characters. The first character goes to the left bound, even when that is
// the highest index.
module swrite_byte_array;
  byte longer [0:5];
  byte shorter [0:1];
  byte down [5:2];

  initial begin
    longer = '{default: 8'h7f};
    $swrite(longer, "n=%0d", 12);
    $swrite(shorter, "n=%0d", 12);
    $swrite(down, "n=%0d", 12);
    $write("longer");
    for (int i = 0; i <= 5; i++) $write(" %h", longer[i]);
    $write("\n");
    $display("shorter %h %h", shorter[0], shorter[1]);
    $display("down[5] %h, [4] %h, [3] %h, [2] %h", down[5], down[4], down[3], down[2]);
  end
endmodule
