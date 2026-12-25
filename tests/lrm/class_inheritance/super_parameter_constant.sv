// 8.15: a parameter reached through super is not a constant expression.
module t;
  class Base #(int W = 4);
  endclass

  class Derived extends Base #(5);
    localparam int W = 9;
    function void show();
      localparam int X = super.W;
    endfunction
  endclass
endmodule
