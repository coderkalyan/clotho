// 8.17, 8.7: super.new runs first, then the properties of the class, then its
// constructor body, from the root class down; a missing super.new is inserted.
module t;
  function automatic int trace(string s, int v);
    $display("%s", s);
    return v;
  endfunction

  class A;
    int a = trace("A property", 1);
    function new(int n);
      $display("A body n=%0d a=%0d", n, a);
    endfunction
  endclass

  class B extends A;
    int b = trace("B property", 2);
    function new();
      super.new(trace("B argument", 7));
      $display("B body a=%0d b=%0d", a, b);
    endfunction
  endclass

  class C extends B;
    int c = trace("C property", 3);
  endclass

  class D extends C;
    int d = trace("D property", 4);
    function new();
      $display("D body c=%0d d=%0d", c, d);
    endfunction
  endclass

  initial begin
    D d;
    d = new;
    $display("done %0d", d.d);
  end
endmodule
