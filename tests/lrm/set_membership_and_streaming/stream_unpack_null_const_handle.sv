// Ruling on 11.4.14.1 and 8.19: an unpack may not assign a constant property, but it skips a null handle whatever its
// class holds.
module top;
  class C;
    const byte id = 1;
  endclass
  C none;
  byte b;
  initial begin
    {>>{none, b}} = 8'h55;
    $display("%h", b);
  end
endmodule
