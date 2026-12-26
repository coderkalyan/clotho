// An argument is converted to the type of the formal argument. The result has the width and sign
// of the return type (13.5.1, 18.5.11). The low bits of y are 1101.
module t;
  class C;
    rand bit [7:0] y;
    rand int s, u;
    function bit signed [3:0] low_signed(bit [3:0] v);
      return v;
    endfunction
    function bit [3:0] low_unsigned(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y == 8'had;
      s == low_signed(y);
      u == low_unsigned(y);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: s=%0d u=%0d", ret, c.s, c.u);
  end
endmodule
