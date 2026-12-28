// A block that names one element does not constrain the size. The array keeps its size and
// the other elements are randomized. A variable of the caller can be the index (18.4,
// 18.5.7.1, 18.7).
module t;
  class C;
    rand bit [31:0] data[];
  endclass

  C c;
  bit [31:0] old[];
  int ret;
  bit changed;

  initial begin
    c = new;
    c.data = '{1, 2, 3};
    ret = c.randomize() with { data[0] == 5; };
    // Each of the other elements keeps its value with probability 2**-32.
    changed = c.data[1] != 2 && c.data[2] != 3;
    $display("data[0]: %0d, size %0d, %0d, others changed %0d", ret, c.data.size(),
             c.data[0], changed);
    for (int k = 1; k < 3; k++) begin
      old = c.data;
      ret = c.randomize() with { data[k] == 50 + k; };
      changed = 1;
      foreach (old[i]) if (i != k && c.data[i] == old[i]) changed = 0;
      $display("data[%0d]: %0d, size %0d, %0d, others changed %0d", k, ret, c.data.size(),
               c.data[k], changed);
    end
  end
endmodule
