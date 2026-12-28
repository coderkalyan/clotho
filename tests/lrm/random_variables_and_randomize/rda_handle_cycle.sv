// 18.5.8 a): the set of objects to randomize is found recursively, through the
// arrays of the objects already found. Handles that lead back to an object
// already in the set add nothing, so the call ends.
module top;
  class Node;
    rand int v;
    rand Node kids[$];
  endclass

  Node root = new;
  Node mid = new;
  Node leaf = new;
  int ok;

  initial begin
    root.kids.push_back(mid);
    mid.kids.push_back(root);
    mid.kids.push_back(mid);
    mid.kids.push_back(leaf);
    ok = root.randomize();
    $display("ok=%0d root=%0d mid=%0d leaf=%0d", ok, root.v != 0, mid.v != 0,
             leaf.v != 0);
    $display("kids: %0d %0d %0d", root.kids.size(), mid.kids.size(),
             leaf.kids.size());
  end
endmodule
