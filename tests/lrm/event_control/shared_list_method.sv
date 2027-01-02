// LRM 8.7, 8.20, 9.4.2. The same for a write made by a virtual method or a constructor.
module by_virtual_method;
  int a, b, x;
  class Base;
    virtual function void copy(); endfunction
  endclass
  class Copier extends Base;
    virtual function void copy(); b = a; endfunction
  endclass
  Base h;
  always @(a or b) x = a + b;
  always @(a or b) h.copy();
  initial begin
    Copier c;
    c = new;
    h = c;
    #1 b = 7;
    #1 a = 3;
  end
endmodule

module by_constructor;
  int a, b, x;
  class Mark;
    function new(); b = a; endfunction
  endclass
  (* maybe_unused *) Mark m;
  always @(a or b) x = a + b;
  always @(a or b) m = new;
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module top;
  by_virtual_method u1();
  by_constructor    u2();
  initial begin
    #3 $display("virtual method: %0d", u1.x);
    $display("constructor: %0d", u2.x);
  end
endmodule
