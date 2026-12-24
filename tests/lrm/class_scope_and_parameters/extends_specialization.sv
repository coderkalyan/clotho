// 8.25: a base class is the default specialization, a given one, or one that depends
// on the parameters of the derived class.
class C #(type T = bit);
  virtual function int width();
    return $bits(T);
  endfunction
endclass
class D1 #(type P = shortint) extends C;
endclass
class D2 #(type P = shortint) extends C #(integer);
endclass
class D3 #(type P = shortint) extends C #(P);
endclass

module t;
  D1 #(byte) d1 = new;
  D2 #(byte) d2 = new;
  D3 #(byte) d3 = new;
  D3 d3_default = new;
  C #(byte) base;
  initial begin
    $display("C: %0d", d1.width());
    $display("C#(integer): %0d", d2.width());
    $display("C#(P): %0d", d3.width());
    $display("C#(P), P default: %0d", d3_default.width());
    base = d3;
    $display("base handle: %0d", base.width());
  end
endmodule
