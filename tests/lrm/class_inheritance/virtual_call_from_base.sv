// 8.20: a virtual method called inside a base class method is the object's, also when
// the base class method was itself reached through super.
module t;
  class Base;
    virtual function string tag();
      return "base";
    endfunction
    function string plain();
      return {tag(), " ", this.tag()};
    endfunction
    virtual function string describe();
      return {"describe ", tag()};
    endfunction
  endclass

  class Derived extends Base;
    virtual function string tag();
      return "derived";
    endfunction
    virtual function string describe();
      return {"super ", super.describe()};
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    $display("%s", d.plain());
    $display("%s", d.describe());
  end
endmodule
