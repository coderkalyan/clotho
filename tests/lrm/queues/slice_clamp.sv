// 7.10.1: a lower bound below 0 is taken as 0 and an upper bound above $ as $. A
// slice wholly outside the queue is empty.
module top;
  int q[$] = {10, 20, 30, 40, 50};
  int r[$];

  function void cut(string tag, int a, int b);
    r = q[a:b];
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    cut("low", -2, 1);
    cut("high", 3, 9);
    cut("both", -5, 99);
    cut("one below", -1, -1);
    cut("one above", 5, 5);
    cut("all below", -3, -1);
    cut("all above", 6, 9);
  end
endmodule
