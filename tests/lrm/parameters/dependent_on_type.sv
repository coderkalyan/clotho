// 23.10.3: a default is converted to the overriding type of the type parameter it is declared with.
module m;
  parameter type T = int;
  parameter T p3 = 7;
  task show();
    real r;
    r = p3 / 2;
    $display("%f", r);
  endtask
endmodule
module top;
  m u0();
  m #(logic [1:0]) u1();
  m #(real) u2();
  initial begin
    u0.show();
    u1.show();
    u2.show();
  end
endmodule
