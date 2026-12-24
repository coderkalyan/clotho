// 8.23, 8.25: every class in a :: chain can carry its own parameter values, and a
// nested class uses the parameters of the specialization that contains it.
class Outer #(int N = 1);
  class Inner #(int M = 2);
    static function int code();
      return N * 10 + M;
    endfunction
  endclass
  class Plain;
    int w = N;
  endclass
endclass

module t;
  Outer#(7)::Plain p = new;
  Outer#(8)::Plain q = new;
  initial begin
    $display("%0d", Outer#(3)::Inner#(4)::code());
    $display("%0d", Outer#(5)::Inner#()::code());
    $display("%0d", Outer#()::Inner#(6)::code());
    $display("%0d %0d", p.w, q.w);
  end
endmodule
