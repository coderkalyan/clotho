// 18.14.1, 18.14.2: each forked thread is seeded with the next random value of
// its parent: siblings differ, a child does not copy the parent's state, and
// the same fork statement gives new seeds when it is executed again.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   parent, a, b, again;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  task automatic run(output seq_t s);
    fork
      again = draw();
    join
    s = again;
  endtask

  initial begin
    p = process::self();
    p.srandom(5);
    parent = draw();
    p.srandom(5);
    fork
      a = draw();
      b = draw();
    join
    $display("siblings differ: %b", a != b);
    $display("child differs from parent: %b", a != parent);
    run(a);
    run(b);
    $display("second execution differs: %b", a != b);
  end
endmodule
