interface class I;
  pure virtual function string name();
endclass

class B implements I;
  virtual function string name();
    return "B";
  endfunction
  function I me();
    return this;
  endfunction
endclass

class C extends B;
  virtual function string name();
    return "C";
  endfunction
endclass

module top;
  B b;
  C c;
  I i;
  initial begin
    b = new;
    c = new;
    i = b;
    $display("B object: %s", i.name());
    i = c;
    $display("C object: %s", i.name());
    i = c.me();
    $display("C through this in B: %s", i.name());
  end
endmodule
