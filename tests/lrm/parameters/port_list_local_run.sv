// 6.20.4: after localparam, every declaration up to the next parameter keyword is local.
module m #(A = 1, localparam B = 2, int C = 3, parameter D = 4, E = 5);
  task show();
    $display("%0d %0d %0d %0d %0d", A, B, C, D, E);
  endtask
endmodule
module top;
  m u0();
  m #(10, 40, 50) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
