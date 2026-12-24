// 6.19.3: an output argument of type int would assign an integer to the enumeration passed.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  task get(output int v);
    v = 1;
  endtask
  initial get(c);
endmodule
