// The definition must be of the basic type the forward typedef names.
module top;
  typedef enum t; typedef struct {int a;} t;
  initial $display("done");
endmodule
