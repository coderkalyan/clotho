// 6.20.2: x and z survive in an untyped or ranged parameter and become 0 in a 2-state one.
module m #(parameter U = 4'b1x0z, parameter [5:0] R = 4'bx0z1, parameter bit [3:0] B = 4'b1x0z);
  task show();
    $display("%b %b %b", U, R, B);
  endtask
endmodule
module top;
  m u0();
  m #(2'bz1, 2'bx1, 4'bzx11) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
