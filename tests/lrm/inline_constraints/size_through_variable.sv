// The class relates the size to a variable, and the block constrains only that variable. The
// block still takes part when the size is chosen (18.3, 18.4, 18.7).
module t;
  class C;
    rand bit [7:0] data[];
    rand bit [3:0] len;
    constraint sizes { data.size() == len; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    for (int n = 3; n >= 0; n--) begin
      ret = c.randomize() with { len == n; };
      $display("returned %0d: len %0d, size %0d", ret, c.len, c.data.size());
    end
  end
endmodule
