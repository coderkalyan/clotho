// 10.8, 6.20.2: a typed parameter gives its value a context; an untyped one does not.
module m #(parameter logic [7:0] T = 4'd15 + 4'd1, parameter U = 4'd15 + 4'd1);
  task show();
    $display("%0d %0d", T, U);
  endtask
endmodule
module top;
  m u0();
  m #(4'd9 + 4'd8, 4'd9 + 4'd8) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
