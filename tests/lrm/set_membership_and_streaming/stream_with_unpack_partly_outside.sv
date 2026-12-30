// 11.4.14.4: a range partly outside a fixed-size array takes the bits of all its elements and writes those inside.
module top;
  byte i, z;
  byte f [2:4];
  initial begin
    {>>{i, f with [i +: 2], z}} = 32'h01_11_22_33;
    $display("below %h %h %h %h %h", i, f[2], f[3], f[4], z);
    f = '{default: 0};
    {>>{i, f with [i +: 2], z}} <= 32'h04_44_55_66;
    #1 $display("above %h %h %h %h %h", i, f[2], f[3], f[4], z);
  end
endmodule
