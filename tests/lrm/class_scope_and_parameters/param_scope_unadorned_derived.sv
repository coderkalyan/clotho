// 8.25.1: a derived class is outside the scope of its parameterized base class, so
// the unadorned name of the base cannot prefix :: there.
class C #(int p = 1);
endclass

class D extends C #(5);
  function int get();
    return C::p;
  endfunction
endclass

module t;
  D d = new;
  initial $display("%0d", d.get());
endmodule
