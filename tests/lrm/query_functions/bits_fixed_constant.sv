// 20.6.2: $bits of a fixed-size unpacked type or variable is a constant that can size a declaration.
module top;
  typedef struct {
    logic valid;
    bit [8:1] data;
    byte a [2];
  } rec_t;
  shortint grid [2][3];
  logic [$bits(rec_t)-1:0] by_type;
  logic [$bits(grid)-1:0] by_variable;
  initial begin
    $display("type %0d", $bits(by_type));
    $display("variable %0d", $bits(by_variable));
  end
endmodule
