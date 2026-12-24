// 11.4.14.3: if the source has more bits than needed, they are taken from its left end.
module top;
  byte a, b;
  logic [23:0] source = 24'h123456;
  initial begin
    {>>{a, b}} = source;
    $display("vector source %h %h", a, b);
    {>>{a}} = {>>{source}};
    $display("stream source %h", a);
  end
endmodule
