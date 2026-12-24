// 6.19.3: an integer passed to an input argument of an enumerated type needs a cast.
module top;
  typedef enum {red, green, blue} color_t;
  task show(input color_t v);
    $display("show %0d", v);
  endtask
  initial show(1);
endmodule
