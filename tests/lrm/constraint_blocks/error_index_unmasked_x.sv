// An index with x bits that no connective discards is an evaluation error (18.5.12, 7.4.5).
class XUnmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { a[k] == 1; }
endclass

module t;
  XUnmasked x1 = new;
  int ok;

  initial begin
    x1.y = 7;
    ok = x1.randomize();
    $display("x unmasked %0d y=%0d", ok, x1.y);
  end
endmodule
