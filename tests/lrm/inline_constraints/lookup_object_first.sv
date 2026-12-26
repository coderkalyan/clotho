// A name refers to the member of the object before an argument or a property of the caller.
// Names that the object does not have are found in the caller (18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  class D;
    int x = 1000;
    int y = 20;

    function int doit(C f, int x, int z);
      return f.randomize() with { x == y + z; };
    endfunction
  endclass

  C c;
  D d;
  int ret;

  initial begin
    c = new;
    d = new;
    ret = d.doit(c, 2000, 3);
    $display("returned %0d: %0d, caller %0d", ret, c.x, d.x);
  end
endmodule
