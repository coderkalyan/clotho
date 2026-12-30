// A block can set the size and constrain the elements. Its foreach covers the new size, and
// a guard on the loop variable prevents an index before the first element (18.5.7.1,
// 18.5.12, 18.7).
module t;
  class C;
    rand bit [15:0] data[];
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    for (int n = 4; n >= 0; n -= 2) begin
      ret = c.randomize() with {
        foreach (data[i])
          if (i > 0) data[i] == data[i - 1] + 1;
          else data[i] == 10 * n;
        data.size() == n;
      };
      $write("returned %0d, size %0d:", ret, c.data.size());
      foreach (c.data[i]) $write(" %0d", c.data[i]);
      $write("\n");
    end
  end
endmodule
