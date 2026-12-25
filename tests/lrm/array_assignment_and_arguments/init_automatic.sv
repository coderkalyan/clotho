module top;
  initial begin
    for (int i = 0; i < 2; i++) begin
      automatic int e [] = '{i, i + 10};
      automatic int q [$] = e;
      automatic int c [] = q;
      e[0] = 9;
      q.push_back(5);
      $display("entry %0d: queue %0d: %0d %0d %0d", i, q.size(), q[0], q[1], q[2]);
      $display("entry %0d: dynamic %0d: %0d %0d", i, c.size(), c[0], c[1]);
    end
    $finish;
  end
endmodule
