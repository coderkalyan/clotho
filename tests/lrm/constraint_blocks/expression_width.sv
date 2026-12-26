// The solver computes at the width of the expression: an 8-bit sum wraps, and a sum
// compared with a 32-bit literal keeps its carry (18.3, 11.6.1).
module t;
  class Wrap;
    rand bit [7:0] a, b;
    constraint c { a + b == 8'd5; a > 8'd5; }
  endclass

  class Carry;
    rand bit [7:0] a, b;
    constraint c { a + b == 300; }
  endclass

  Wrap w;
  Carry y;
  bit wrap_ok, carry_ok;

  initial begin
    w = new;
    y = new;
    wrap_ok = 1;
    carry_ok = 1;
    repeat (100) begin
      if (w.randomize() != 1 || int'(w.a) + int'(w.b) != 261) wrap_ok = 0;
      if (y.randomize() != 1 || int'(y.a) + int'(y.b) != 300) carry_ok = 0;
    end
    $display("8-bit sum wraps: %0d", wrap_ok);
    $display("32-bit sum keeps the carry: %0d", carry_ok);
  end
endmodule
