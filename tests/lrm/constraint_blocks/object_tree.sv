// The ordered tree of 18.5.8 with two levels of heap nodes. The handles have the type of the leaf
// class, but the constraints of the objects apply. No call fails, because all nodes are solved
// together (18.5.2, 18.5.8).
module t;
  class A;
    rand bit [2:0] v;
  endclass

  class B extends A;
    rand A left;
    rand A right;
    constraint heapcond { left.v <= v; right.v > v; }
  endclass

  B root, l, r;
  int failures;
  bit wrong;

  initial begin
    root = new;
    l = new;
    r = new;
    root.left = l;
    root.right = r;
    l.left = new;
    l.right = new;
    r.left = new;
    r.right = new;
    repeat (1000) begin
      if (root.randomize() != 1) failures++;
      else if (l.v > root.v || r.v <= root.v || l.left.v > l.v || l.right.v <= l.v
               || r.left.v > r.v || r.right.v <= r.v)
        wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("order: %s", wrong ? "wrong" : "ok");
  end
endmodule
