// 8.20: the implementation used is that of the latest class, up to the object's own,
// that overrides the method, whichever class that is. An override is virtual without
// the keyword, also for calls through its own class.
module t;
  class A;
    virtual function string f();
      return "A.f";
    endfunction
    virtual function string g();
      return "A.g";
    endfunction
    virtual function string h();
      return "A.h";
    endfunction
  endclass

  class B extends A;
    virtual function string f();
      return "B.f";
    endfunction
    function string h();
      return "B.h";
    endfunction
  endclass

  class C extends B;
    virtual function string g();
      return "C.g";
    endfunction
    function string h();
      return "C.h";
    endfunction
  endclass

  initial begin
    A a;
    B b;
    C c;
    b = new;
    a = b;
    $display("B object: %s %s", a.f(), a.g());
    $display("B object, no keyword: %s", a.h());
    c = new;
    a = c;
    b = c;
    $display("C object: %s %s", a.f(), a.g());
    $display("C object, no keyword: through A %s through B %s", a.h(), b.h());
  end
endmodule
