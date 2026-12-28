// A variable of the caller can guard a size constraint. If the guard is false, the size is
// not constrained and the array is not resized (18.4, 18.5.12, 18.7).
module t;
  class C;
    rand bit [7:0] data[$:7];
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    for (int n = 3; n >= 0; n--) begin
      ret = c.randomize() with { if (n != 2) data.size() == n + 1; };
      $display("n=%0d: %0d, size %0d", n, ret, c.data.size());
    end
  end
endmodule
