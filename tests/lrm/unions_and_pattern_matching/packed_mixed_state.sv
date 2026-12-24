module test;
  typedef union packed { bit [3:0] two; logic [3:0] four; } u_t;
  u_t u;

  initial begin
    u.four = 4'b1x0z;
    $display("whole %b four %b two %b", u, u.four, u.two);
    u.two = 4'b0110;
    $display("four %b", u.four);
  end
endmodule
