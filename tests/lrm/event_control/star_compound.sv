// 9.4.2.2 with 11.4.1, by ruling: y += a is y = y + a, so y is read and waited
// for. The same goes for z++.
module top;
  int a = 0, y = 0, z = 0;

  always @* y += a;
  always @* z++;

  initial begin
    #1 a = 1;
    #1 $display("after a: y=%0d", y);
    y = 10;
    #1 $display("after y: y=%0d", y);
    z = 5;
    #1 $display("after z: z=%0d", z);
  end
endmodule
