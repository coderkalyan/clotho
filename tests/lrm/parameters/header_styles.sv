// 23.2.3: port ranges follow the parameters of both header styles, and a localparam in the port list.
module non_ansi(in, out);
  parameter MSB = 3, LSB = 0;
  input [MSB:LSB] in;
  output [MSB:LSB] out;
  assign out = ~in;
  task show();
    $display("%0d %b", $bits(out), out);
  endtask
endmodule
module decoder
  #(num_code_bits = 3, localparam num_out_bits = 1 << num_code_bits)
  (input [num_code_bits-1:0] A, output logic [num_out_bits-1:0] Y);
  always_comb begin
    Y = '0;
    Y[A] = 1'b1;
  end
  task show();
    $display("%0d %b", $bits(Y), Y);
  endtask
endmodule
module top;
  wire [5:0] o;
  wire [7:0] y8;
  wire [3:0] y4;
  non_ansi #(7, 2) u1(6'b010011, o);
  decoder u2(3'd6, y8);
  decoder #(2) u3(2'd3, y4);
  initial begin
    #1;
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
