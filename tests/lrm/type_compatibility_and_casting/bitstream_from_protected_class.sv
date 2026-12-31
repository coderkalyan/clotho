// 6.24.3: a handle of a class with protected members may not be cast to bits outside of its class.
module top;
  class C;
    protected int x = 1;
  endclass
  C o = new;
  initial begin
    $display("%0d", int'(o));
  end
endmodule
