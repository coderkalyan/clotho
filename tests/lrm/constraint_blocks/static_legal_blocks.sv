// A static constraint block is shared by all instances of its class (18.5.10). An extern static
// prototype is completed by a static block outside the class, and a pure static constraint is
// overridden by a static block of the subclass. Each fixes the variable: 5, 6 and 7.
module t;
  class S1;
    rand bit [3:0] v;
    static constraint k { v == 5; }
  endclass

  class S2;
    rand bit [3:0] v;
    extern static constraint k;
  endclass
  static constraint S2::k { v == 6; }

  virtual class P;
    rand bit [3:0] v;
    pure static constraint k;
  endclass

  class Q extends P;
    static constraint k { v == 7; }
  endclass

  initial begin
    automatic S1 a = new;
    automatic S2 b = new;
    automatic Q q = new;
    automatic int r;
    r = a.randomize();
    $display("s1 %0d %0d", r, a.v);
    r = b.randomize();
    $display("s2 %0d %0d", r, b.v);
    r = q.randomize();
    $display("pure %0d %0d", r, q.v);
  end
endmodule
