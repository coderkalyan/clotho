// 18.14.1, 18.14.2: seeding the root thread of a subtree determines its
// children and grandchildren, wherever the subtree is moved.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, root;
  seq_t   child, grandchild_a, grandchild_b;
  seq_t   child_1, grandchild_a_1, grandchild_b_1;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  task subtree();
    fork
      begin
        fork
          grandchild_a = draw();
          grandchild_b = draw();
        join
        child = draw();
      end
    join
  endtask

  initial begin
    p = process::self();
    p.srandom(5);
    subtree();
    child_1 = child;
    grandchild_a_1 = grandchild_a;
    grandchild_b_1 = grandchild_b;
    fork
      void'(draw());
      begin
        root = process::self();
        void'(draw());
        root.srandom(5);
        subtree();
      end
    join
    $display("child: %b", child == child_1);
    $display("first grandchild: %b", grandchild_a == grandchild_a_1);
    $display("second grandchild: %b", grandchild_b == grandchild_b_1);
  end
endmodule
