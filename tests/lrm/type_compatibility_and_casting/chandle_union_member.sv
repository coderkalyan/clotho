// An untagged union cannot contain a chandle.
module top;
  typedef union {chandle c; int i;} u_t;
  initial $display("done");
endmodule
