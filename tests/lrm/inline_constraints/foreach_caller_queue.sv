// A foreach over a queue of the caller covers the elements that it has at each call. Every
// call excludes the values drawn before, so the fifth one has no solution (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [1:0] x;
  endclass

  C c;
  bit [1:0] used[$];
  int ret;
  bit [3:0] seen;

  initial begin
    c = new;
    repeat (5) begin
      ret = c.randomize() with { foreach (used[i]) x != used[i]; };
      $display("returned %0d", ret);
      if (ret == 1) begin
        used.push_back(c.x);
        seen[c.x] = 1;
      end
    end
    $display("seen %b", seen);
  end
endmodule
