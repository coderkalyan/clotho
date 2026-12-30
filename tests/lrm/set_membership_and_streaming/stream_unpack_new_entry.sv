// 7.8.7, 11.4.14.3: an element of an associative array that is an unpack target is allocated if it does not exist.
module top;
  byte aa [int];
  byte b;
  initial begin
    {>>{aa[3], b}} = 16'h1122;
    $display("%0d: %h %h", aa.num(), aa[3], b);
  end
endmodule
