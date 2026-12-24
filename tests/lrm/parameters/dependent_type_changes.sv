// 6.20.2, 23.10.3: an untyped default takes its type from the final value, so it can stop being real.
module m;
  parameter A = 5.0;
  parameter H = (A + 8) / 2;
  task show();
    real r;
    r = H;
    $display("%f", r);
  endtask
endmodule
module top;
  m u0();
  m #(5) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
