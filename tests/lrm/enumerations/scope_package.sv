// 6.19, 26.3: a wildcard import makes the members visible along with the type.
package pkg;
  typedef enum {red, green, blue} color_t;
endpackage

module top;
  import pkg::*;
  color_t c;
  initial begin
    c = green;
    $display("%s %0d", c.name(), blue);
  end
endmodule
