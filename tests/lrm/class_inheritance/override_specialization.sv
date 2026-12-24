// 8.20 example 2: the prototype is compared per specialization; that the default
// specialization would not match does not matter to E #(int).
module t;
  class Base;
    virtual function int f(int a);
      return a;
    endfunction
  endclass

  class E #(type Y = logic) extends Base; virtual function int f(Y a); return a * 2; endfunction endclass E #(int) v;

  initial begin
    Base b;
    v = new;
    b = v;
    $display("%0d", b.f(4));
  end
endmodule
