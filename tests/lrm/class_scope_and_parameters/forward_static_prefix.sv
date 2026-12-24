// 6.18, 8.23: the restriction on incomplete prefixes is on selecting a type; static
// properties and parameters can be reached through one.
typedef class C;

class H;
  static function int get();
    C::n = C::n + 1;
    return C::n * C::K;
  endfunction
endclass

class C;
  static int n = 2;
  localparam int K = 5;
endclass

module t;
  initial $display("%0d", H::get());
endmodule
