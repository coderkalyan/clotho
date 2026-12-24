// 8.18, 8.7: a protected constructor cannot be called from outside the class.
module t;
  class Base;
    int n;
    protected function new(int v);
      n = v;
    endfunction
  endclass

  initial begin
    Base b;
    b = new(5);
  end
endmodule
