// In soft a -> b the whole implication is soft. It holds with mode 0 if length contradicts the
// right side, and is discarded if mode has to be 1 (18.5.13, the Packet example).
module t;
  class Packet;
    rand bit mode;
    rand int length;
    constraint deflt {
      soft length inside {32, 1024};
      soft mode -> length == 1024;
    }
  endclass

  Packet p;
  int ret;
  bit failed, mode_1_seen;

  initial begin
    p = new;
    repeat (1000) begin
      if ((p.randomize() with { length == 1512; }) != 1) failed = 1;
      if (p.mode) mode_1_seen = 1;
    end
    if (failed) $display("a call failed");
    $display("length 1512: mode 1 seen: %0d", mode_1_seen);
    ret = p.randomize() with { length == 1512; mode == 1; };
    $display("length 1512, mode 1: returned %0d mode=%0d length=%0d", ret, p.mode, p.length);
  end
endmodule
