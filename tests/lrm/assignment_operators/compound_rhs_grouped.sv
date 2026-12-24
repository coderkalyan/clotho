// 11.4.1, 11.3.2: the whole right-hand expression is the operand, since assignment binds last.
module top;
  int a;
  initial begin
    a = 10; a *= 2 + 3;     $display("%0d", a);
    a = 10; a -= 4 - 1;     $display("%0d", a);
    a = 10; a += 0 ? 1 : 2; $display("%0d", a);
  end
endmodule
