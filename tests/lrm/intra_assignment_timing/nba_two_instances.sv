// Each instance has its own pending assignment, released by its own signals.
module waiter #(int V = 1) (input logic a, input logic b);
  int q = 0;
  initial q <= @(posedge a or posedge b) V;
endmodule
module t;
  logic a0 = 0, b0 = 0, a1 = 0, b1 = 0;
  waiter #(1) u0 (a0, b0);
  waiter #(2) u1 (a1, b1);
  initial begin
    #1 a0 = 1;
    #1 $display("first %0d %0d", u0.q, u1.q);
    b1 = 1;
    #1 $display("second %0d %0d", u0.q, u1.q);
  end
endmodule
