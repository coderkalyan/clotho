// 7.10.1: a slice is empty when either bound has an x or z bit.
module top;
  int q[$] = {10, 20, 30, 40};
  int r[$];

  function void cut(string tag, integer a, integer b);
    r = q[a:b];
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    cut("lower x", 'x, 2);
    cut("upper x", 0, 'x);
    cut("lower z", 'z, 2);
    cut("upper one x bit", 0, 2'b1x);
  end
endmodule
