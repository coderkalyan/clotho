// 7.10.1: writing element $+1 appends it, whether the index is written with $ or
// is any other expression with that value.
module top;
  int q[$] = {1, 2};
  int n;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q[$+1] = 3;
    show("dollar");
    n = q.size();
    q[n] = 4;
    show("variable");
  end
endmodule
