// 8.25, 8.13: a class can extend its type parameter; the members of the class the
// parameter resolves to are inherited, and hide the names around the class.
int tag = 99;

class C #(type T = bit);
  int tag = $bits(T);
endclass

class D4 #(type P = C#(longint)) extends P;
  function int get();
    return tag;
  endfunction
endclass

module t;
  D4 a = new;
  D4 #(C#(byte)) b = new;
  C #(byte) base;
  initial begin
    $display("default %0d", a.get());
    $display("override %0d", b.get());
    base = b;
    $display("base handle %0d", base.tag);
  end
endmodule
