// 8.25.1, 8.23: a nested class is within the scope of the parameterized class, so C::
// is legal there and is the specialization that contains it.
class C #(int p = 1);
  class Inner;
    static function int get();
      return C::p;
    endfunction
  endclass
endclass

module t;
  initial $display("%0d", C#(7)::Inner::get());
endmodule
