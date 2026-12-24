// 24.5: a program's thread may call a method of a program class through a base
// class handle that a package holds.
package k;
  class B;
    virtual function void f();
      $display("base method");
    endfunction
  endclass
  B h;
endpackage

module top;
  p u();
endmodule

program p;
  class D extends k::B;
    virtual function void f();
      $display("program method");
    endfunction
  endclass
  D d;
  initial begin
    d = new;
    k::h = d;
    k::h.f();
  end
endprogram
