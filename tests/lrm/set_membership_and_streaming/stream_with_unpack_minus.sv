// 11.4.14.4: in an unpack, [4 -: 2] ends at index 4, and index 3 is filled first.
module top;
  byte a [0:5];
  initial begin
    {>>{a with [4 -: 2]}} = 16'hAABB;
    $display("%h %h %h %h", a[2], a[3], a[4], a[5]);
  end
endmodule
