// 6.20.2, 6.12.1: an integral value of a real parameter becomes real, x and z bits as zero.
module m;
  parameter real R = 1;
  task show();
    $display("%f", R / 2);
  endtask
endmodule
module top;
  m u0();
  m #(5) u1();
  m #(7 / 2) u2();
  m #(4'b1x1z) u3();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
