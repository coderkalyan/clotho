// 8.17 note 2, 8.20: a virtual method called from a superclass constructor is the one
// of the object being constructed.
module t;
  class Base;
    function new();
      $display("constructing %s", name());
    endfunction
    virtual function string name();
      return "base";
    endfunction
  endclass

  class Mid extends Base;
    virtual function string name();
      return "mid";
    endfunction
  endclass

  class Leaf extends Mid;
    virtual function string name();
      return "leaf";
    endfunction
  endclass

  initial begin
    Base b;
    Mid m;
    Leaf l;
    b = new;
    m = new;
    l = new;
  end
endmodule
