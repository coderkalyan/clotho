// 11.4.14.3: an unpack gives each target its own number of bits, from left to right.
module top;
  logic [7:0] a;
  bit [3:0] b;
  logic [11:0] c;
  initial begin
    {>>{a, b, c}} = 24'h123456;
    $display("%h %h %h", a, b, c);
  end
endmodule
