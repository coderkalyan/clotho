interface class I;
  pure virtual function string f();
endclass

class C implements I;
  virtual function :initial string f();
    return "C";
  endfunction
endclass

class Base;
  virtual function string f();
    return "Base";
  endfunction
endclass

class D extends Base implements I;
  virtual function :extends string f();
    return "D";
  endfunction
endclass

module top;
  C c;
  D d;
  I i;
  initial begin
    c = new;
    d = new;
    i = c;
    $display("initial, interface only: %s", i.f());
    i = d;
    $display("extends, superclass too: %s", i.f());
  end
endmodule
