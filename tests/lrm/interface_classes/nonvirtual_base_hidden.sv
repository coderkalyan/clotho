interface class I;
  pure virtual function string f();
endclass

class Base;
  function string f();
    return "Base";
  endfunction
endclass

class Ext extends Base implements I;
  virtual function string f();
    return "Ext";
  endfunction
endclass

module top;
  Ext e;
  Base b;
  I i;
  initial begin
    e = new;
    b = e;
    i = e;
    $display("through Base: %s", b.f());
    $display("through I: %s", i.f());
  end
endmodule
