// The same index error, compared with 0. The read of 0 that the error would give is not used: the
// error fails the call (18.5.12, 7.4.5).
class UnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 0; }
endclass

module t;
  UnmaskedZero z = new;
  int ok;

  initial begin
    z.y = 7;
    ok = z.randomize();
    $display("unmasked zero %0d y=%0d", ok, z.y);
  end
endmodule
