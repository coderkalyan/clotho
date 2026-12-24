// 8.18, 8.7: a protected constructor can be called by a subclass.
module t;
  class Base;
    int n;
    protected function new(int v);
      n = v;
    endfunction
  endclass

  class Derived extends Base;
    function new();
      super.new(5);
    endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    d = new;
    b = d;
    $display("protected %0d", b.n);
  end
endmodule
