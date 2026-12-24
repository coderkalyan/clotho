// 11.4.14.1: an associative array is streamed in index-sorted order.
module top;
  byte aa [int];
  logic [23:0] r;
  initial begin
    aa[5] = 8'h55;
    aa[1] = 8'h11;
    aa[3] = 8'h33;
    r = {>>{aa}};
    $display("%h", r);
  end
endmodule
