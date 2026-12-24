// 8.13: a final class may itself extend a class and be constructed.
module t;
  class Base;
    virtual function int f();
      return 1;
    endfunction
  endclass

  class :final Leaf extends Base;
    virtual function int f();
      return 2;
    endfunction
  endclass

  class Other extends Base; endclass

  initial begin
    Base b;
    Leaf l;
    Other o;
    l = new;
    b = l;
    $display("leaf %0d", b.f());
    o = new;
    b = o;
    $display("other %0d", b.f());
  end
endmodule
