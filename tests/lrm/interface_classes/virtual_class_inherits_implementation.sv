interface class I;
  pure virtual function string f();
  pure virtual function string g();
endclass

virtual class Base;
  virtual function string f();
    return "Base.f";
  endfunction
  pure virtual function string g();
endclass

virtual class V extends Base implements I;
endclass

class C extends V;
  virtual function string g();
    return "C.g";
  endfunction
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
    $display("inherited body: %s", i.f());
    $display("inherited prototype: %s", i.g());
  end
endmodule
