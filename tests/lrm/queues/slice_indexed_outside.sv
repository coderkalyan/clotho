// 7.10.1, 11.5.1: an indexed slice of a queue is the slice with the equivalent
// bounds, so it is cut to the queue like Q[a:b] and not filled with defaults.
module top;
  int q[$] = {1, 2, 3};
  int r[$];
  integer x = 'x;

  function void show(string tag);
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    r = q[2 +: 4];
    show("above");
    r = q[1 -: 4];
    show("below");
    r = q[5 +: 2];
    show("wholly outside");
    r = q[x +: 2];
    show("unknown base");
  end
endmodule
