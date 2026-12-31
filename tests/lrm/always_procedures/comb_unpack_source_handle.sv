// Ruling on 9.2.2.2.1: a handle that is used to reach an object adds nothing to the sensitivity of always_comb, also as the
// source of an unpack.
module top;
  class C;
    byte a = 3;
  endclass
  C h = new, other = new;
  byte source, stream, cast;
  always_comb {>>{source}} = h;
  always_comb {>>{stream}} = {>>{h}};
  always_comb cast = byte'(h);
  initial begin
    other.a = 9;
    #1 h = other;
    #1 $display("%0d %0d %0d", source, stream, cast);
  end
endmodule
