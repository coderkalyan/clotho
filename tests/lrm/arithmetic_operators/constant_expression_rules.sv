// 11.2.1: constant expressions use the same operators, so elaboration follows
// the same size and sign rules as simulation.
module test;
  localparam logic [4:0]   CARRY  = 4'd15 + 4'd1;
  localparam logic [7:0]   CONCAT = {4'd15 + 4'd2};
  localparam logic [7:0]   MIXED  = 4'shf + 4'd0;
  localparam int           NEG    = -4'sd12 / 32'sd3;
  localparam int           POWNEG = 32'sd2 ** -32'sd1;
  localparam logic [7:0]   POWEXP = 8'd2 ** (2'd3 + 2'd1);
  localparam logic [127:0] WIDE   = 128'd5 ** 8'd30;
  initial begin
    $display("CARRY %h", CARRY);
    $display("CONCAT %h", CONCAT);
    $display("MIXED %h", MIXED);
    $display("NEG %0d", NEG);
    $display("POWNEG %0d", POWNEG);
    $display("POWEXP %h", POWEXP);
    $display("WIDE %0d", WIDE);
  end
endmodule
