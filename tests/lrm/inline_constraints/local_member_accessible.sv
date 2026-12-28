// The place of the call decides about access. In a method of the class, a local member of
// another object of that class is found, and in a method of a subclass a protected one
// (8.18, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    local int n;
    protected int p;

    function new(int n);
      this.n = n;
      this.p = n + 1;
    endfunction

    function int use_local(C other);
      return other.randomize() with { x == n; };
    endfunction
  endclass

  class D extends C;
    function new(int n);
      super.new(n);
    endfunction

    function int use_protected(D other);
      return other.randomize() with { x == p; };
    endfunction
  endclass

  int n = 5;
  int p = 6;
  D caller, d;
  int ret;

  initial begin
    caller = new(100);
    d = new(200);
    ret = caller.use_local(d);
    $display("local: %0d, %0d", ret, d.x);
    ret = caller.use_protected(d);
    $display("protected: %0d, %0d", ret, d.x);
  end
endmodule
