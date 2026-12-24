// 8.23: List::Node is a different type from Tree::Node.
class List;
  class Node;
    int v;
  endclass
endclass
class Tree;
  class Node;
    int v;
  endclass
endclass

module t;
  List::Node a;
  Tree::Node b;
  initial begin
    b = new;
    a = b;
  end
endmodule
