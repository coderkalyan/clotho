// A randc variable of the object that the identifier list leaves out keeps its cycle, and a
// constraint of the block takes the value the call gives it (18.4.2, 18.5, 18.7).
module t;
  class C;
    randc bit [1:0] n;
    rand bit [1:0] x;
    function int run();
      return randomize() with (x) { x == n; };
    endfunction
  endclass
  C c;
  bit [3:0] seen;
  int ret;
  initial begin
    c = new;
    repeat (4) begin
      ret = c.run();
      $display("%0d %0d", ret, c.x == c.n);
      seen[c.n] = 1;
    end
    $display("%b", seen);
  end
endmodule
