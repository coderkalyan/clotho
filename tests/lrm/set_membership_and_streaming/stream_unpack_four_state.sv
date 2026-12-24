// 11.4.14.3: x and z become 0 in 2-state targets only.
module top;
  bit [7:0] b;
  logic [7:0] l;
  initial begin
    {>>{b, l}} = 16'b1xz0_11x0_1xz0_11x0;
    $display("%b %b", b, l);
  end
endmodule
