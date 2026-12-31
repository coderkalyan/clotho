// In the index of a queue whose size the call chooses, $ is the last index of the new queue (7.10,
// 18.4). Before each call the queue has 6 elements. An index below 0 is excluded (ruling),
// although 0 read there would differ from 3.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] q[$];
    constraint size { q.size() inside {[1:3]}; }
    constraint c { q[$ - y] != 3; }
  endclass

  C c;
  bit failed, outside, wrong;
  bit seen[4][4];

  initial begin
    c = new;
    repeat (500) begin
      c.q = '{0, 0, 0, 0, 0, 0};
      if (c.randomize() != 1) failed = 1;
      if (c.y >= c.q.size()) outside = 1;
      else begin
        if (c.q[c.q.size() - 1 - c.y] == 3) wrong = 1;
        if (c.q.size() < 4) seen[c.q.size()][c.y] = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("index outside: %0d", outside);
    $display("wrong element: %0d", wrong);
    for (int n = 1; n < 4; n++) begin
      $write("size %0d:", n);
      for (int j = 0; j < 4; j++) if (seen[n][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
