// Packed types of equal size do not match when their bounds or structure differ.
module top;
  typedef logic [1:0][3:0] nibbles_t;
  typedef struct packed {logic [3:0] a, b;} pair_t;
  typedef enum logic [7:0] {ONE = 1} enum_t;
  localparam bit range = type(logic [0:7]) == type(logic [7:0]);
  localparam bit dims = type(nibbles_t) == type(logic [7:0]);
  localparam bit structure = type(pair_t) == type(logic [7:0]);
  localparam bit enumeration = type(enum_t) == type(logic [7:0]);
  localparam bit scalar = type(logic) == type(logic [0:0]);
  initial begin
    $display("range %b", range);
    $display("dims %b", dims);
    $display("struct %b", structure);
    $display("enum %b", enumeration);
    $display("scalar %b", scalar);
  end
endmodule
