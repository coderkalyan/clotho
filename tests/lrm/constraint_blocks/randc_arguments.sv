// randomize(x) goes on with the cycle of x and leaves y and its cycle alone. An argument that is
// not declared randc does not become cyclic (18.4.2, 18.11).
module t;
  class C;
    randc bit [1:0] x, y;
    bit [1:0] v;
  endclass

  C c;
  int failures;
  bit x_wrong, y_wrong, y_changed, v_repeats;
  bit [1:0] old_y, old_v;
  bit [3:0] seen_x, seen_y;

  // 1000 calls repeat no value of v in succession with probability below 1e-120.
  initial begin
    repeat (100) begin
      c = new;
      seen_x = 0;
      seen_y = 0;
      repeat (2) begin
        if (c.randomize() != 1) failures++;
        seen_x[c.x] = 1;
        seen_y[c.y] = 1;
      end
      old_y = c.y;
      repeat (2) begin
        if (c.randomize(x) != 1) failures++;
        seen_x[c.x] = 1;
        if (c.y != old_y) y_changed = 1;
      end
      repeat (2) begin
        if (c.randomize() != 1) failures++;
        seen_y[c.y] = 1;
      end
      if (seen_x != 4'b1111) x_wrong = 1;
      if (seen_y != 4'b1111) y_wrong = 1;
    end
    repeat (1000) begin
      old_v = c.v;
      if (c.randomize(v) != 1) failures++;
      if (c.v == old_v) v_repeats = 1;
    end
    $display("failures: %0d", failures);
    $display("cycle of the argument: %s", x_wrong ? "wrong" : "ok");
    $display("cycle of the other: %s", y_wrong ? "wrong" : "ok");
    $display("value of the other: %s", y_changed ? "wrong" : "ok");
    $display("v is not cyclic: %b", v_repeats);
  end
endmodule
