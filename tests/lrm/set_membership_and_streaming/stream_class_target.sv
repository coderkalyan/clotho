// 11.4.14, 6.24.3: assigning a stream casts it to the target's type, and a class cannot be the destination.
module top;
  class C;
    byte a;
  endclass
  C o;
  byte b = 8'h11;
  initial begin
    o = new;
    o = {>>{b}};
  end
endmodule
