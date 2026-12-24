// 6.20.3: a type parameter may be restricted to interface class types.
package p;
  interface class I;
    pure virtual function int get();
  endclass
  class D implements I;
    virtual function int get();
      return 8;
    endfunction
  endclass
endpackage
module m #(type interface class H);
  H h;
  p::D d;
  task show();
    d = new;
    h = d;
    $display("%0d", h.get());
  endtask
endmodule
module top;
  m #(p::I) u();
  initial u.show();
endmodule
