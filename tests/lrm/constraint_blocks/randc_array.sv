// Every element of a randc array is a randc variable with a cycle and an order of its own (18.4,
// 18.4.2).
module t;
  class C;
    randc bit [1:0] a[3];
  endclass

  C c;
  int failures;
  bit incomplete, different;
  bit [3:0] seen[3];

  // Two elements are equal in all 400 calls with probability below 1e-100.
  initial begin
    c = new;
    repeat (100) begin
      foreach (seen[i]) seen[i] = 0;
      repeat (4) begin
        if (c.randomize() != 1) failures++;
        foreach (seen[i]) seen[i][c.a[i]] = 1;
        if (c.a[0] != c.a[1]) different = 1;
      end
      foreach (seen[i]) if (seen[i] != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
    $display("elements differ: %b", different);
  end
endmodule
