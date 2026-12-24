interface class I;
  pure virtual function string name();
endclass

class C implements I;
  virtual function string name();
    return "C";
  endfunction
endclass

class D implements I;
  virtual function string name();
    return "D";
  endfunction
endclass

module top;
  C c;
  D d;
  I i, r;
  bit sel;
  initial begin
    c = new;
    d = new;
    i = d;
    sel = 1;
    r = sel ? c : i;
    $display("class first, true: %s", r.name());
    r = sel ? i : c;
    $display("interface first, true: %s", r.name());
    sel = 0;
    r = sel ? c : i;
    $display("class first, false: %s", r.name());
    r = sel ? i : c;
    $display("interface first, false: %s", r.name());
  end
endmodule
