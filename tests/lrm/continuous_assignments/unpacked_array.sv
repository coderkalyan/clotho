// A whole unpacked array of nets follows an array of variables. Elements correspond from
// left to right, not by index.
module top;
  logic [3:0] v [2:0];
  wire [3:0] w [1:3];
  assign w = v;
  initial begin
    v[2] = 4'd3; v[1] = 4'd2; v[0] = 4'd1;
    #1 $display("w[1]=%0d w[2]=%0d w[3]=%0d", w[1], w[2], w[3]);
    v[2] = 4'd9;
    #1 $display("w[1]=%0d w[2]=%0d w[3]=%0d", w[1], w[2], w[3]);
  end
endmodule
