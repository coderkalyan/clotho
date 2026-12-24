// 8.23: classes of one name in different scopes are different classes.
module t;
  class Node;
    function int id();
      return 1;
    endfunction
  endclass

  class List;
    class Node;
      Node link;
      function int id();
        return 2;
      endfunction
    endclass
    static function int make();
      Node n;
      n = new;
      return n.id();
    endfunction
  endclass

  class Tree;
    class Node;
      function int id();
        return 3;
      endfunction
    endclass
  endclass

  Node a = new;
  List::Node b = new;
  Tree::Node c = new;

  initial begin
    $display("module %0d", a.id());
    $display("list %0d", b.id());
    $display("tree %0d", c.id());
    b.link = new;
    $display("inside node %0d", b.link.id());
    $display("inside list %0d", List::make());
  end
endmodule
