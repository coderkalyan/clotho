// 8.15: super reaches the parameters of the base class that the subclass overrides.
module t;
  class Base #(int W = 4);
    localparam int L = W * 2;
  endclass

  class Derived extends Base #(5);
    localparam int W = 9;
    localparam int L = 1;
    function void show();
      int x = super.W;
      int y = super.L;
      $display("super %0d %0d", x, y);
      $display("own %0d %0d", W, L);
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    d.show();
  end
endmodule
