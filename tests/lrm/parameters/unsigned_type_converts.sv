// 6.20.2: an unsigned type with no range is the parameter's type; logic alone is one bit.
module m #(byte unsigned P = 300, logic F = 2'b10);
  task show();
    $display("%0d %0d", $bits(P), P);
    $display("%0d %b", $bits(F), F);
  endtask
endmodule
module top;
  m u0();
  m #(-1, 3'b101) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
