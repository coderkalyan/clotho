// 8.16, 8.22, 6.22.1 h: a class of a package is one type in every module that imports
// it, and each module may extend it.
package p;
  class A;
    virtual function string who();
      return "A";
    endfunction
  endclass

  class B extends A;
    int v = 9;
    virtual function string who();
      return "B";
    endfunction
  endclass

  function automatic A make();
    B b = new;
    return b;
  endfunction

  function automatic string ask(A a);
    return a.who();
  endfunction
endpackage

module first;
  import p::*;

  class Own extends A;
    virtual function string who();
      return "own of first";
    endfunction
  endclass

  initial begin
    A a;
    B b;
    Own o;
    int ok;
    a = make();
    ok = $cast(b, a);
    $display("first: cast %0d", ok);
    $display("first: v %0d", b.v);
    o = new;
    $display("first: %s", ask(o));
  end
endmodule

module second;
  import p::*;

  class Own extends A;
    virtual function string who();
      return "own of second";
    endfunction
  endclass

  initial begin
    A a;
    B b;
    Own o;
    int ok;
    #1;
    a = make();
    ok = $cast(b, a);
    $display("second: cast %0d", ok);
    $display("second: v %0d", b.v);
    o = new;
    $display("second: %s", ask(o));
  end
endmodule

module t;
  first f();
  second s();
endmodule
