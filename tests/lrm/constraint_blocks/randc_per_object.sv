// A randc variable that is not static has a cycle in each object (18.4.2).
module t;
  class C;
    randc bit [1:0] x;
  endclass

  C a, b;
  int failures;
  bit incomplete;
  bit [3:0] seen_a, seen_b;

  initial begin
    a = new;
    b = new;
    repeat (50) begin
      seen_a = 0;
      seen_b = 0;
      repeat (4) begin
        if (a.randomize() != 1) failures++;
        seen_a[a.x] = 1;
        if (b.randomize() != 1) failures++;
        seen_b[b.x] = 1;
      end
      if (seen_a != 4'b1111 || seen_b != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
