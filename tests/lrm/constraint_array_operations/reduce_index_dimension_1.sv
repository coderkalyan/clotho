// The index method takes a dimension, and 1 is the dimension the reduction iterates over
// (7.12.4). Legal neighbor of reduce_index_dimension_2.
module t;
  class C;
    rand int n;
    bit [3:0] m[3][2];
    constraint c { n == m.sum() with (item.index(1)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
