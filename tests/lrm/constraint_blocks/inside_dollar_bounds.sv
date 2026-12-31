// `$` as a bound of a set in a constraint: the lowest or highest value of the type that the left
// operand has by itself, in the order of the comparison with the other bound (11.4.13).
module t;
  parameter P = $;

  class Unsigned;
    // 8'd5 makes the comparison unsigned, where the lowest value is 0.
    rand bit signed [7:0] s;
    constraint c { s inside {[$:8'd5]}; }
  endclass

  class Parameter;
    rand bit [1:0] a, b;
    int low = 2;
    constraint c { (a + b) inside {[low:P]}; }
  endclass

  // Each member compares on its own: `~x` is 8 bits beside `8'h10`, also in a set with a
  // 32-bit 0. A real bound compares as real numbers.
  class State;
    bit [7:0] x = 0;
    int st = 5;
    rand bit p, q, r;
    constraint c {
      p == ((~x) inside {0, [8'h10:$]});
      q == (st inside {[1.5:$]});
      r == (st inside {[$:9.5]});
    }
  endclass

  Unsigned u;
  Parameter pm;
  State st;
  bit u_seen[-128:127], p_seen[0:6];
  bit failed;

  // Each value below is one of at most 16 solutions, so 1000 calls miss it with probability
  // below 1e-28.
  int ok;

  initial begin
    u = new;
    pm = new;
    st = new;
    repeat (1000) begin
      if (u.randomize() != 1) failed = 1;
      u_seen[u.s] = 1;
      if (pm.randomize() != 1) failed = 1;
      p_seen[int'(pm.a) + int'(pm.b)] = 1;
    end
    if (failed) $display("a call failed");
    $write("[$:8'd5]:");
    for (int i = -128; i < 128; i++) if (u_seen[i]) $write(" %0d", i);
    $write("\n[low:P]:");
    for (int i = 0; i <= 6; i++) if (p_seen[i]) $write(" %0d", i);
    $write("\n");
    ok = st.randomize();
    $display("state: %0d %0d %0d %0d", ok, st.p, st.q, st.r);
    pm.low = 4;
    $display("[4:P]: returned %0d", pm.randomize());
  end
endmodule
