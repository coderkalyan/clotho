// 6.20.2: with no type and no range, a real final value makes the parameter real.
module m;
  parameter P = 7;
  task show();
    real r;
    r = P / 2;
    $display("%f", r);
  endtask
endmodule
module top;
  m u0();
  m #(7.0) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
