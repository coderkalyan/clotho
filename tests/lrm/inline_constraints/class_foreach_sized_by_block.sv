// A foreach of the class covers the array with the size that the inline block gives it
// (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [15:0] data[];
    constraint elements { foreach (data[i]) data[i] == 2 * i + 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { data.size() == 3; };
    $write("returned %0d, size %0d:", ret, c.data.size());
    foreach (c.data[i]) $write(" %0d", c.data[i]);
    $write("\n");
  end
endmodule
