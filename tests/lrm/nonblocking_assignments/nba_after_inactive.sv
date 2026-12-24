// 4.4.2.4, 4.5: the NBA region waits until the Inactive region is empty, however
// many #0 iterations that takes.
module top;
  int a;

  initial begin
    a = 1;
    a <= 2;
    #0 $display("first #0 a=%0d", a);
    #0;
    #0 $display("third #0 a=%0d", a);
    #1 $display("later a=%0d", a);
  end
endmodule
