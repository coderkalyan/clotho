class Base;
  virtual function string id();
    return "Base";
  endfunction
endclass

class Derived extends Base;
  int extra = 7;
  virtual function string id();
    return "Derived";
  endfunction
endclass

interface class MakeDerived;
  pure virtual function Derived make();
endclass

interface class MakeBase;
  pure virtual function Base make();
endclass

class Maker implements MakeDerived, MakeBase;
  virtual function Derived make();
    make = new;
  endfunction
endclass

module top;
  Maker m;
  MakeDerived md;
  MakeBase mb;
  Derived d;
  Base b;
  initial begin
    m = new;
    md = m;
    mb = m;
    d = md.make();
    b = mb.make();
    $display("MakeDerived: %s %0d", d.id(), d.extra);
    $display("MakeBase: %s", b.id());
  end
endmodule
