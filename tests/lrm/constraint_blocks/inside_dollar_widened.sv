// $ is the lowest or highest value of the type that the expression has by itself, also if the items
// widen it. A sum of two 2-bit variables is compared in 32 bits here, but $ is 3 if they are
// unsigned, and -2 or 1 if they are signed (11.4.13).
module t;
  class Empty;
    rand bit [1:0] a, b;
    constraint c { (a + b) inside {[4:$]}; }
  endclass

  class High;
    rand bit [1:0] a, b;
    constraint c { (a + b) inside {[2:$]}; }
  endclass

  class SignedLow;
    rand bit signed [1:0] a, b;
    constraint c { (a + b) inside {[$:-1]}; }
  endclass

  class SignedHigh;
    rand bit signed [1:0] a, b;
    constraint c { (a + b) inside {[0:$]}; }
  endclass

  Empty e;
  High h;
  SignedLow sl;
  SignedHigh sh;
  bit h_seen[-4:6], sl_seen[-4:6], sh_seen[-4:6];
  bit failed;
  int ret;

  // Each sum below has at least 2 of at most 10 solutions, so 1000 calls miss it with probability
  // below 1e-90.
  initial begin
    e = new;
    h = new;
    sl = new;
    sh = new;
    ret = e.randomize();
    $display("[4:$]: returned %0d", ret);
    repeat (1000) begin
      if (h.randomize() != 1) failed = 1;
      h_seen[int'(h.a) + int'(h.b)] = 1;
      if (sl.randomize() != 1) failed = 1;
      sl_seen[int'(sl.a) + int'(sl.b)] = 1;
      if (sh.randomize() != 1) failed = 1;
      sh_seen[int'(sh.a) + int'(sh.b)] = 1;
    end
    if (failed) $display("a call failed");
    $write("[2:$]:");
    for (int i = -4; i <= 6; i++) if (h_seen[i]) $write(" %0d", i);
    $write("\nsigned [$:-1]:");
    for (int i = -4; i <= 6; i++) if (sl_seen[i]) $write(" %0d", i);
    $write("\nsigned [0:$]:");
    for (int i = -4; i <= 6; i++) if (sh_seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
