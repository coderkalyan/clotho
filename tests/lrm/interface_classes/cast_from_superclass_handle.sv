interface class I;
  pure virtual function string name();
endclass

class Base;
endclass

class D extends Base implements I;
  virtual function string name();
    return "D";
  endfunction
endclass

module top;
  D d;
  Base b;
  I i;
  int ok;
  initial begin
    d = new;
    b = d;
    ok = $cast(i, b);
    $display("implementing object: %0d", ok);
    b = new;
    ok = $cast(i, b);
    $display("plain object: %0d", ok);
    $display("handle after both: %s", i.name());
  end
endmodule
