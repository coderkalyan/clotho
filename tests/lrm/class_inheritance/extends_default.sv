// 8.17: with extends Base(default) the implicit constructor has the superclass's
// arguments, and a written one passes on those of its default keyword.
module t;
  class Base;
    string name;
    int n;
    function new(string name, int n = 2);
      this.name = name;
      this.n = n;
    endfunction
  endclass

  class Implicit extends Base(default);
  endclass

  class Explicit extends Base(default); int size; function new(int size, default); this.size = size; endfunction endclass

  initial begin
    Implicit i;
    Explicit e;
    i = new("one");
    $display("implicit %s %0d", i.name, i.n);
    i = new("two", 5);
    $display("implicit %s %0d", i.name, i.n);
    e = new(9, "three", 6);
    $display("explicit %s %0d size %0d", e.name, e.n, e.size);
  end
endmodule
