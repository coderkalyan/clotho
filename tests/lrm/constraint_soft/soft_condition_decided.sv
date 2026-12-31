// A soft constraint under a random condition is kept if the condition can be false: g is always 0,
// as with a hard constraint (18.5.13.1, last property of the model; question 1 of weights-details).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { g -> soft x == 0; x == 3; }
  endclass

  C c;
  bit failed, g_1_seen;

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g) g_1_seen = 1;
    end
    if (failed) $display("a call failed");
    $display("g 1 seen: %0d", g_1_seen);
  end
endmodule
