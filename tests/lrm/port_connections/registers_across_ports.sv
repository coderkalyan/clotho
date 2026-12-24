// 23.3.3, 4.9.6, 4.9.4: a clock crosses ports in the Active region, before any
// nonblocking update. A register whose clock passes one more port than that of
// the register feeding it still samples the old value.
module stage(input clk, input [7:0] d, output logic [7:0] q = 8'h00);
  always @(posedge clk) q <= d;
endmodule

module deeper(input clk, input [7:0] d, output wire [7:0] q);
  stage s(clk, d, q);
endmodule

module top;
  logic clk = 1'b0;
  logic [7:0] d = 8'h00;
  wire [7:0] q1, q2;
  stage s1(clk, d, q1);
  deeper s2(clk, q1, q2);

  task clock_in(input logic [7:0] value);
    d = value;
    #1 clk = 1'b1;
    #1 $display("after %h: %h %h", value, q1, q2);
    clk = 1'b0;
    #1;
  endtask

  initial begin
    clock_in(8'h11);
    clock_in(8'h22);
    clock_in(8'h33);
  end
endmodule
