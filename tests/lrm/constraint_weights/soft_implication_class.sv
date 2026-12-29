// In soft a -> b the whole implication is soft. It holds with mode 0 if a derived class contradicts
// the right side, and is discarded if mode also has to be 1 (18.5.13, the Packet example).
module t;
  class Packet;
    rand bit mode;
    rand int length;
    constraint deflt {
      soft length inside {32, 1024};
      soft mode -> length == 1024;
    }
  endclass

  class Long extends Packet;
    constraint fixed_length { length == 1512; }
  endclass

  class LongMode extends Long;
    constraint fixed_mode { mode == 1; }
  endclass

  Long l;
  LongMode m;
  int ret;
  bit failed, mode_1_seen;

  initial begin
    l = new;
    repeat (100) begin
      if (l.randomize() != 1) failed = 1;
      if (l.mode) mode_1_seen = 1;
    end
    if (failed) $display("a call failed");
    $display("length 1512: mode 1 seen: %0d", mode_1_seen);
    m = new;
    ret = m.randomize();
    $display("length 1512, mode 1: returned %0d mode=%0d length=%0d", ret, m.mode, m.length);
  end
endmodule
