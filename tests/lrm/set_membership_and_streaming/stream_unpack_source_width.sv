// Ruling on 11.4.14.3 with 10.7: the source of an unpack has its own width; a cast is needed to keep a carry.
module top;
  logic c;
  logic [7:0] s;
  logic [7:0] a = 8'hFF;
  logic [7:0] b = 8'h01;
  logic [7:0] x = 8'hFF;
  initial begin
    {>>{c, s}} = 9'(a + b);
    $display("sum %b %h", c, s);
    {>>{x}} = 1;
    $display("32-bit literal %h", x);
  end
endmodule
