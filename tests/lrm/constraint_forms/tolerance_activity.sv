// The center of a tolerance range can be inactive for one call or until further notice. The
// range is then the one around the value that it has at the call (18.8, 18.11).
module t;
  class C;
    rand int x, a;
    int b;
    constraint c { x inside {[a +/- b]}; }
  endclass

  C c;
  bit seen_x[32], seen_inactive[32];
  bit failed;

  initial begin
    c = new;

    c.a = 8;
    c.b = 2;
    repeat (300) begin
      if (c.randomize(x) != 1 || c.a != 8 || c.b != 2) failed = 1;
      if (c.x >= -16 && c.x < 16) seen_x[c.x + 16] = 1;
      else failed = 1;
    end
    $display("value random, failed: %0d", failed);
    $write("x:");
    foreach (seen_x[i]) if (seen_x[i]) $write(" %0d", i - 16);
    $write("\n");

    failed = 0;
    c.a.rand_mode(0);
    c.a = -4;
    c.b = 1;
    repeat (300) begin
      if (c.randomize() != 1 || c.a != -4 || c.b != 1) failed = 1;
      if (c.x >= -16 && c.x < 16) seen_inactive[c.x + 16] = 1;
      else failed = 1;
    end
    $display("center inactive, failed: %0d", failed);
    $write("x:");
    foreach (seen_inactive[i]) if (seen_inactive[i]) $write(" %0d", i - 16);
    $write("\n");
  end
endmodule
