// In a ring each object takes part once, with its constraint on the next one. Values that do not
// decrease around the ring are all equal (18.5.8).
module t;
  class Node;
    rand bit [1:0] n;
    rand Node link;
    constraint sorted { n <= link.n; }
  endclass

  Node nodes[3];
  int failures;
  bit different;
  bit [3:0] seen;

  // A value is missing after 1000 calls with probability below 1e-120.
  initial begin
    foreach (nodes[i]) nodes[i] = new;
    foreach (nodes[i]) nodes[i].link = nodes[(i + 1) % 3];
    repeat (1000) begin
      if (nodes[0].randomize() != 1) failures++;
      if (nodes[0].n != nodes[1].n || nodes[1].n != nodes[2].n) different = 1;
      seen[nodes[0].n] = 1;
    end
    $display("failures: %0d", failures);
    $display("all equal: %s", different ? "wrong" : "ok");
    $display("values seen: %b", seen);
  end
endmodule
