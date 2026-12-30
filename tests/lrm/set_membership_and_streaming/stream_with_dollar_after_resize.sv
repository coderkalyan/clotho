// 11.4.14.4, 7.10.1: $ in a range is the last index of the queue as an operand before the range has left it.
module top;
  byte n;
  byte q [$];
  initial begin
    {>>{n, q with [0 +: n], q with [$+1 +: 2]}} = 48'h03_0A_0B_0C_0D_0E;
    $display("%p", q);
    q = '{1};
    {>>{q with [$+1 +: 2], q with [$+1 : $+2]}} = 32'h02_03_04_05;
    $display("%p", q);
    q = '{1};
    {<<8{q with [$+1 +: 1], q with [$+1 +: 2]}} = 24'h04_03_02;
    $display("%p", q);
  end
endmodule
