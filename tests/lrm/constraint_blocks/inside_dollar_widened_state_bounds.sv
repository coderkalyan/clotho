// As inside_dollar_widened.sv, with bounds that are not constants: `$` is still the lowest or
// highest value of the type that the left operand has by itself (11.4.13).
module t;
  class High;
    rand bit [1:0] a, b;
    int low;
    constraint c { (a + b) inside {[low:$]}; }
  endclass

  class SignedLow;
    rand bit signed [1:0] a, b;
    int high;
    constraint c { (a + b) inside {[$:high]}; }
  endclass

  class RandomBound;
    rand bit [1:0] a, b;
    rand bit [7:0] low;
    constraint c { low == 2; (a + b) inside {6, [low:$]}; }
  endclass

  class StateOperand;
    bit [1:0] x = 3, y = 3;
    rand bit z, w;
    constraint c {
      z == ((x + y) inside {[4:$]});
      w == ((x + y) inside {[2:$]});
    }
  endclass

  High h;
  SignedLow s;
  RandomBound r;
  StateOperand o;
  bit h_seen[-4:6], s_seen[-4:6], r_seen[-4:6];
  bit failed;

  // Each sum below has at least 1 of at most 16 solutions, so 1000 calls miss it with probability
  // below 1e-28.
  int ok;

  initial begin
    h = new;
    s = new;
    r = new;
    o = new;
    h.low = 2;
    s.high = -1;
    repeat (1000) begin
      if (h.randomize() != 1) failed = 1;
      h_seen[int'(h.a) + int'(h.b)] = 1;
      if (s.randomize() != 1) failed = 1;
      s_seen[int'(s.a) + int'(s.b)] = 1;
      if (r.randomize() != 1) failed = 1;
      r_seen[int'(r.a) + int'(r.b)] = 1;
    end
    if (failed) $display("a call failed");
    $write("[low:$]:");
    for (int i = -4; i <= 6; i++) if (h_seen[i]) $write(" %0d", i);
    $write("\nsigned [$:high]:");
    for (int i = -4; i <= 6; i++) if (s_seen[i]) $write(" %0d", i);
    $write("\n6 or [random:$]:");
    for (int i = -4; i <= 6; i++) if (r_seen[i]) $write(" %0d", i);
    $write("\n");
    o.z = 1;
    o.w = 1;
    ok = o.randomize();
    $display("state operands: %0d %0d %0d", ok, o.z, o.w);
    h.low = 4;
    $display("[4:$]: returned %0d", h.randomize());
  end
endmodule
