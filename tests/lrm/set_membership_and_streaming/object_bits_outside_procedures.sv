// Ruling on 6.21: outside procedural code the handle can be read, and so can the size of an object if no property
// changes it. A stream of a whole queue refers to no element.
module top;
  class C;
    byte a = 1;
  endclass
  C h = new;
  byte q [$];
  wire is_null = h == null;
  wire integer size = $bits(h);
  wire [15:0] bits = {>>{q}};
  initial begin
    #1 $display("%b %0d %h", is_null, size, bits);
    q = '{8'h12, 8'h34};
    #1 $display("%b %0d %h", is_null, size, bits);
    h = null;
    #1 $display("%b %0d %h", is_null, size, bits);
  end
endmodule
