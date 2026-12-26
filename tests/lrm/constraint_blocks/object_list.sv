// All nodes of a linked list are solved together, whatever its length. Four increasing values of 2
// bits have one solution (18.5.8, 18.5.12).
module t;
  class Node;
    rand bit [1:0] n;
    rand Node link;
    constraint sorted { if (link != null) n < link.n; }
  endclass

  Node nodes[4];
  int ret;

  initial begin
    foreach (nodes[i]) nodes[i] = new;
    for (int i = 0; i < 3; i++) nodes[i].link = nodes[i + 1];
    ret = nodes[0].randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret, nodes[0].n, nodes[1].n, nodes[2].n, nodes[3].n);
  end
endmodule
