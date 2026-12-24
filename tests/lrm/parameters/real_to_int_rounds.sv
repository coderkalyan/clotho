// 6.20.2, 6.12.1: a real assigned to an integral parameter is rounded, halves away from zero.
module m;
  parameter int P = 2.5;
  task show();
    real r;
    r = P;
    $display("%f", r);
  endtask
endmodule
module top;
  m u0();
  m #(-2.5) u1();
  m #(2.4) u2();
  initial begin
    u0.show();
    u1.show();
    u2.show();
  end
endmodule
