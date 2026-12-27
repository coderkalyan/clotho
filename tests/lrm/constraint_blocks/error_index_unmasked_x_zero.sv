// The same x index, compared with 0 (18.5.12, 7.4.5).
class XUnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { a[k] == 0; }
endclass

module t;
  XUnmaskedZero x2 = new;
  int ok;

  initial begin
    x2.y = 7;
    ok = x2.randomize();
    $display("x unmasked zero %0d y=%0d", ok, x2.y);
  end
endmodule
