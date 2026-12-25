// 7.10.5: the bound limits the bounded variable. A value read from it can be
// used, and stored in an unbounded queue, without that limit.
module top;
  int b[$:1] = {1, 2};
  int q[$];

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q = {b, b};
    show("concatenated");
    q = b;
    q.push_back(3);
    show("assigned");
  end
endmodule
