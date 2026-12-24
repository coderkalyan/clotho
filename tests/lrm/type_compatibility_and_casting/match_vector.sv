// A vector matches a type of predefined width when state, sign, width and the range [width-1:0] agree.
// reg is another name of logic, and realtime of real.
module top;
  localparam bit same_byte = type(bit signed [7:0]) == type(byte);
  localparam bit ascending = type(bit signed [0:7]) == type(byte);
  localparam bit offset = type(bit signed [8:1]) == type(byte);
  localparam bit other_sign = type(bit [7:0]) == type(byte);
  localparam bit other_state = type(logic signed [7:0]) == type(byte);
  localparam bit same_integer = type(logic signed [31:0]) == type(integer);
  localparam bit same_time = type(logic [63:0]) == type(time);
  localparam bit reg_logic = type(reg [3:0]) == type(logic [3:0]);
  localparam bit real_time = type(realtime) == type(real);
  initial begin
    $display("byte %b", same_byte);
    $display("ascending %b", ascending);
    $display("offset %b", offset);
    $display("sign %b", other_sign);
    $display("state %b", other_state);
    $display("integer %b", same_integer);
    $display("time %b", same_time);
    $display("reg %b", reg_logic);
    $display("realtime %b", real_time);
  end
endmodule
