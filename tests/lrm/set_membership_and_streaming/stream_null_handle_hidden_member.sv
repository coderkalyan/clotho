// 11.4.14.1: a null member handle is skipped, so the local member of its class does not make the stream illegal.
module top;
  class Inner;
    local byte x;
  endclass
  class Outer;
    byte a = 8'h11;
    Inner h;
  endclass
  Outer o;
  byte q [$];
  initial begin
    o = new;
    q = {>>{o}};
    $display("%0d: %h", q.size(), q[0]);
  end
endmodule
