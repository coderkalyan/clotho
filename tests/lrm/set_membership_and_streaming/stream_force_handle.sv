// Ruling on 6.21 with 10.6.2: a stream through a handle writes class properties, which cannot be forced.
module top;
  class C;
    byte a;
  endclass
  C o;
  initial begin
    o = new;
    force {>>{o}} = 8'h11;
  end
endmodule
