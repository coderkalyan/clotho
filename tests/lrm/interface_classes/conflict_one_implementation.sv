interface class I1;
  pure virtual function string f();
endclass

interface class I2;
  pure virtual function string f();
endclass

virtual class Base;
  pure virtual function string f();
endclass

class Ext extends Base implements I1, I2;
  virtual function string f();
    return "Ext";
  endfunction
endclass

module top;
  Ext e;
  Base b;
  I1 i1;
  I2 i2;
  initial begin
    e = new;
    b = e;
    i1 = e;
    i2 = e;
    $display("through Base: %s", b.f());
    $display("through I1: %s", i1.f());
    $display("through I2: %s", i2.f());
  end
endmodule
