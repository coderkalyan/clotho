// Packed types of different sizes are assignment compatible, so a cast to a wider one extends.
module top;
  typedef struct packed {bit [7:0] a; bit [15:0] b;} s_t;
  s_t s;
  initial begin
    s = 24'h987654;
    $display("extend %h", int'(s));
  end
endmodule
