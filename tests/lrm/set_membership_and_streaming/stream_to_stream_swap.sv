// 11.4.14: a stream may be assigned to a stream; the source is packed before any target is written.
module top;
  byte a = 8'h11;
  byte b = 8'h22;
  initial begin
    {>>{a, b}} = {>>{b, a}};
    $display("%h %h", a, b);
  end
endmodule
