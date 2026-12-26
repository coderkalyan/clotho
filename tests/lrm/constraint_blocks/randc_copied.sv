// A shallow copy takes over the cyclic state. Both objects then go on with the rest of the cycle
// independently (8.12, 18.4.2).
module t;
  class C;
    randc bit [1:0] x;
  endclass

  C a, b;
  int failures;
  bit a_wrong, b_wrong;
  bit [3:0] seen_a, seen_b;

  initial begin
    repeat (100) begin
      a = new;
      seen_a = 0;
      repeat (2) begin
        if (a.randomize() != 1) failures++;
        seen_a[a.x] = 1;
      end
      b = new a;
      seen_b = seen_a;
      repeat (2) begin
        if (a.randomize() != 1) failures++;
        seen_a[a.x] = 1;
      end
      repeat (2) begin
        if (b.randomize() != 1) failures++;
        seen_b[b.x] = 1;
      end
      if (seen_a != 4'b1111) a_wrong = 1;
      if (seen_b != 4'b1111) b_wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("original: %s", a_wrong ? "wrong" : "ok");
    $display("copy: %s", b_wrong ? "wrong" : "ok");
  end
endmodule
