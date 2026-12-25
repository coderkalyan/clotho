// 20.6.1, 8.25: a type parameter of a class resolves to the type of each
// specialization.
class P #(type T = int);
  static function string name();
    return $typename(T);
  endfunction
endclass

module top;
  initial begin
    $display("%s", P#(byte)::name());
    $display("%s", P#(real)::name());
  end
endmodule
