// 18.14.1, 18.14.2: a thread is seeded when it is created. Neither numbers the
// parent draws before the children first run, nor the order in which the
// children draw, change what they get.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   x, y, x1, y1;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  task automatic run(int parent_draws, int dx, int dy);
    p.srandom(5);
    fork
      begin
        #(dx);
        x = draw();
      end
      begin
        #(dy);
        y = draw();
      end
    join_none
    repeat (parent_draws) void'($urandom);
    #3;
  endtask

  initial begin
    p = process::self();
    run(0, 1, 2);
    x1 = x;
    y1 = y;
    run(3, 1, 2);
    $display("parent draws first: %b %b", x == x1, y == y1);
    run(0, 2, 1);
    $display("children draw in the other order: %b %b", x == x1, y == y1);
  end
endmodule
