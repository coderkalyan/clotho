// 23.10.3: a default type follows overrides of the value and type parameters it uses.
module m #(int W = 4, type T = logic [W-1:0], type U = T);
  task show();
    $display("%0d %0d", $bits(T), $bits(U));
  endtask
endmodule
module top;
  m u0();
  m #(9) u1();
  m #(.T(byte)) u2();
  m #(.U(bit)) u3();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
