// 6.18, 8.23, 8.25: a nested class can be declared forward inside the containing class,
// and is resolved in each specialization of a parameterized one.
class Outer #(type T = int);
  typedef class Inner;
  Inner i;
  function new();
    i = new;
  endfunction
  class Inner;
    T v;
  endclass
endclass

module t;
  Outer#(byte) a = new;
  Outer#(shortint) b = new;
  Outer#(byte)::Inner n;
  initial begin
    n = a.i;
    $display("byte %0d", $bits(n.v));
    $display("shortint %0d", $bits(b.i.v));
  end
endmodule
