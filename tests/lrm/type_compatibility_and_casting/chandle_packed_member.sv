// A packed type cannot contain a chandle.
module top;
  typedef struct packed {chandle c; int i;} s_t;
  initial $display("done");
endmodule
