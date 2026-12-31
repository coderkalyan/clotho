// The iterator visits whole rows, so it has no index in the second dimension (ruling).
module t;
  class C;
    rand int n;
    bit [3:0] m[3][2];
    constraint c { n == m.sum() with (item.index(2)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
