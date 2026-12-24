// 13.4.3: a static method of a class, also of a parameterized one, may be called
// as a constant function.
class C #(parameter int N = 1);
  static function int scale(int a);
    return a * N;
  endfunction
endclass

module top;
  localparam int P = C#(4)::scale(3);

  initial $display("%0d", P);
endmodule
