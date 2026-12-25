// 18.14.1: what a child draws, and seeding the child, do not change the
// parent's sequence.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, c;
  seq_t   a, b, d;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  task automatic run(int child_draws, bit seed_child, output seq_t s);
    p.srandom(5);
    fork
      begin
        c = process::self();
        if (seed_child) c.srandom(77);
        repeat (child_draws) void'($urandom);
      end
    join
    s = draw();
  endtask

  initial begin
    p = process::self();
    run(0, 0, a);
    run(6, 0, b);
    run(0, 1, d);
    $display("after child draws: %b", a == b);
    $display("after child is seeded: %b", a == d);
  end
endmodule
