// 11.4.14.4, 6.24.3: a string in an unpack is a dynamically sized item and takes all but the fixed-size ones.
module top;
  string t;
  byte head, tail;
  initial begin
    {>>{head, t, tail}} = 40'h4142434445;
    $display("unpacked %h %s %h", head, t, tail);
  end
endmodule
