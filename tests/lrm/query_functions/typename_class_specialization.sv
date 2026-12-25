// 20.6.1, 8.25: specializations with different parameters are different types.
class P #(type T = int);
  T v;
endclass

module top;
  P #(byte) a;
  P #(byte) b;
  P #(real) c;
  initial begin
    $display("same %b", $typename(a) == $typename(b));
    $display("different %b", $typename(a) == $typename(c));
  end
endmodule
