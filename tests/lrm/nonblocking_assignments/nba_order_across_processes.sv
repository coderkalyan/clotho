// 10.4.2, 4.6 b): when two processes execute their assignments in a known order,
// here Active before Inactive, the updates keep it, whatever the source order.
module top;
  int a;

  initial begin
    #1;
    #0 a <= 2;
  end

  initial begin
    #1 a <= 1;
  end

  initial #2 $display("a=%0d", a);
endmodule
