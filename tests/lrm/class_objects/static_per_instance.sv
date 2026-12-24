// 6.22, 8.9: a class declared in a module is a different type in each instance
// of the module, so each instance has its own static property.
module unit;
  class C;
    static int n;
  endclass
  function void set(int v);
    C::n = v;
  endfunction
  function int get();
    return C::n;
  endfunction
endmodule

module top;
  unit u1();
  unit u2();
  initial begin
    u1.set(3);
    u2.set(4);
    $display("%0d %0d", u1.get(), u2.get());
  end
endmodule
