// 11.4.14.3, 11.4.14.4: a string in an object takes the bits that a range after it leaves, and an object that is unpacked
// twice, once as a member of another one, has its last value.
module top;
  class Inner;
    byte n = 3;
  endclass
  class Packet;
    byte len = 2;
    Inner inner = new;
    string name = "old";
  endclass
  Packet p = new;
  byte d [$];
  initial begin
    {>>{p.inner, d with [0 +: p.inner.n], p}} = 32'h01_A1_05_06;
    $display("n %0d len %0d name '%s' d %0d", p.inner.n, p.len, p.name, d.size());
    d = {};
    p.name = "old";
    {>>{p, d with [0 +: 1]}} = 40'h03_04_61_62_A1;
    $display("n %0d len %0d name '%s' d %0d", p.inner.n, p.len, p.name, d.size());
  end
endmodule
