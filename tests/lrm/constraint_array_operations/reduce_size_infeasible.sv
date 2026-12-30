// The size is chosen before the reduction is solved (18.5.7.2). Only 3 elements can reach the
// sum 7, so the call returns 0 when it chooses size 1 or 2, and changes nothing (18.6.3).
// That no other size is then tried is a ruling.
module t;
  class C;
    rand bit [1:0] d[];
    constraint size { d.size() inside {[1:3]}; }
    constraint c { d.sum() with (int'(item)) == 7; }
  endclass

  C c;
  bit [1:0] before_call[];
  bit succeeds, fails, wrong_size, changed;

  initial begin
    c = new;
    repeat (200) begin
      before_call = c.d;
      if (c.randomize() == 1) begin
        succeeds = 1;
        if (c.d.size() != 3) wrong_size = 1;
      end else begin
        fails = 1;
        if (c.d != before_call) changed = 1;
      end
    end
    $display("succeeds: %0d", succeeds);
    $display("fails: %0d", fails);
    $display("success with size other than 3: %0d", wrong_size);
    $display("failed call changes the array: %0d", changed);
  end
endmodule
