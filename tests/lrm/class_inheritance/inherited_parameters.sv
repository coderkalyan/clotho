// 8.13, 8.15: parameters of the base specialization are inherited, and are
// constants when named without super.
module t;
  class Base #(int W = 4);
    localparam int L = W * 2;
  endclass

  class Derived extends Base #(6);
    bit [W-1:0] v = '1;
    function int length();
      return L;
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    $display("bits %0d value %0d", $bits(d.v), d.v);
    $display("localparam %0d", d.length());
    $display("scoped %0d", Derived::L);
  end
endmodule
