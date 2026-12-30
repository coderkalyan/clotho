// A #(1) and A #(2) are different classes (8.25), so each has its own block s and
// its own mode.
class A #(int N = 1);
  rand int x;
  static constraint s { x == N; }
endclass

module top;
  A #(1) a;
  A #(2) b;
  initial begin
    a = new;
    b = new;
    a.s.constraint_mode(0);
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    $finish;
  end
endmodule
