// 8.20 example 2: E #() overrides f with a logic argument where the prototype has int.
// The class and its use share a line, as the LRM does not say which is at fault.
module t;
  class Base;
    virtual function int f(int a);
      return a;
    endfunction
  endclass

  class E #(type Y = logic) extends Base; virtual function int f(Y a); return a * 2; endfunction endclass E #() v;
endmodule
