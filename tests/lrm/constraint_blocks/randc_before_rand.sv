// randc variables are solved before rand variables. If y is 3 there is no x, so one call of each
// cycle fails. It changes nothing, and 3 counts as used (18.4.2, 18.6.3; constraint-linked-randc,
// "Neighboring cases").
module t;
  class C;
    randc bit [1:0] y;
    rand bit [1:0] x;
    constraint c { x > y; }
  endclass

  C c;
  int failures;
  bit count_wrong, values_wrong, changed;
  bit [1:0] old_x, old_y;
  bit [3:0] seen;

  initial begin
    c = new;
    repeat (100) begin
      failures = 0;
      seen = 0;
      repeat (4) begin
        old_x = c.x;
        old_y = c.y;
        if (c.randomize() != 1) begin
          failures++;
          if (c.x != old_x || c.y != old_y) changed = 1;
        end
        else begin
          if (c.x <= c.y) values_wrong = 1;
          seen[c.y] = 1;
        end
      end
      if (failures != 1) count_wrong = 1;
      if (seen != 4'b0111) values_wrong = 1;
    end
    $display("one failure in each cycle: %s", count_wrong ? "wrong" : "ok");
    $display("successful calls: %s", values_wrong ? "wrong" : "ok");
    $display("values after a failure: %s", changed ? "wrong" : "ok");
  end
endmodule
