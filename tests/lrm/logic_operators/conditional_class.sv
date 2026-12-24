// 11.4.11: arms of related class types. Two siblings give their closest common
// base class, so the result can be assigned to a variable of that class.
module t;
  class B;
    virtual function string who();
      return "B";
    endfunction
  endclass
  class M extends B;
    virtual function string who();
      return "M";
    endfunction
  endclass
  class D1 extends M;
    virtual function string who();
      return "D1";
    endfunction
  endclass
  class D2 extends M;
    virtual function string who();
      return "D2";
    endfunction
  endclass
  logic one = 1'b1, zero = 1'b0;
  B b, rb;
  M m;
  D1 d1;
  D2 d2;
  initial begin
    b = new;
    d1 = new;
    d2 = new;
    rb = one ? d1 : b;
    $display("derived, base: %s", rb.who());
    rb = zero ? b : d1;
    $display("base, derived: %s", rb.who());
    m = one ? d1 : d2;
    $display("siblings, first: %s", m.who());
    m = zero ? d1 : d2;
    $display("siblings, second: %s", m.who());
  end
endmodule
