module top;
  real u [7:0];
  realtime q [2];
  initial begin
    u[7] = 1.5;
    u[6] = u[7] * 3;
    q[1] = 0.25;
    $display("%.2f %.2f %.2f", u[7], u[6], u[5]);
    $display("%.2f %.2f", q[0], q[1]);
  end
endmodule
